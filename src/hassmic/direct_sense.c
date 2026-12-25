/* The Echo's own senses in direct mode: the light sensor, motion (Wi-Fi, ultrasound), sound detection, the room's
 * temperature and the Wi-Fi's strength, told to an AI that asks (room_sense), and what the Echo does by itself: it says
 * aloud that it heard a smoke alarm or breaking glass, and may send that to a phone.
 *
 * The sensors are the ones Home Assistant gets, with the same settings, off unless switched on.  All of it is worked
 * out on the Echo and kept in memory only: which sound and when, never audio.  It leaves the Echo when somebody asks an AI
 * about the room, and as a phone alert where an address was given (docs/direct.md).
 *
 * mu is a leaf: no other lock is taken and nothing called out under it. */
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "ambtemp.h"
#include "core.h"
#include "direct.h"
#include "direct_sense.h"
#include "http.h"
#include "logread.h"
#include "sound.h"
#include "statefile.h"
#include "ultrasound.h"
#include "wifimotion.h"
#include "wifirssi.h"

#define SAME_S 120                          /* the same sound again so soon is the same event, counted */
#define AGAIN_S 300                         /* an alarm that goes on is told again after so long */
#define WIFI_HOLD_S 30                      /* wifimotion.h: "moving" lasts so long after the last movement */
#define HEARD_MAX 8

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static void (*say)(const char *id, const char *text);
static atomic_int running;

enum { BY_WIFI, BY_ULTRASOUND, WAYS };
static struct { int was, any; time_t since, last; } moved[WAYS] = { { .was = -1 }, { .was = -1 } };      /* mu; any: LAST is one */
static struct { const char *event; int times; time_t last; } heard[HEARD_MAX]; static int nheard;        /* mu; the newest first */
static struct { time_t from, until; } notify;                           /* mu; "tell me when something moves", until 0: nobody asked */
static struct { int seq, busy, ok; char text[160]; time_t at; } sent;   /* mu; the last message to the phone */

static time_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

/* ---------------------------------------------------------------- the phone: a text POSTed to an address, as ntfy takes it */

#define PHONE_MAX 400
static void phone_path(char *out, size_t cap)
{
    const char *d = getenv("HASSMIC_STATE");
    snprintf(out, cap, "%s/direct-phone", d ? d : "/data/local/hassmic/state");
}
static int phone_url(char out[PHONE_MAX + 2])       /* 1: there is one */
{
    char p[300]; FILE *f; phone_path(p, sizeof p); out[0] = 0;
    if ((f = fopen(p, "r"))) { if (!fgets(out, PHONE_MAX + 2, f)) out[0] = 0; fclose(f); }
    out[strcspn(out, "\r\n")] = 0;
    return out[0] != 0;
}
static int ignore(void *arg, const void *d, size_t n) { (void)arg; (void)d; (void)n; return 0; }
/* The address is a secret (whoever knows it reads along): it is in no log line and no answer */
static int push(const char *text, const char *priority, char *why, size_t cap)
{
    char url[PHONE_MAX + 2], prio[40], err[200] = "";
    if (!phone_url(url)) { snprintf(why, cap, "no address"); return -1; }
    snprintf(prio, sizeof prio, "Priority: %s", priority);
    const char *const hdr[] = { "Content-Type: text/plain; charset=utf-8", "Title: Echo", prio, NULL };
    struct http r = { .url = url, .headers = hdr, .body = text, .body_len = strlen(text), .agent = "hassmic", .verify = 1, .connect_s = 8, .total_s = 20, .data = ignore };
    int rc = http_run(&r, err, sizeof err);
    memset(url, 0, sizeof url);
    if (!rc && r.status >= 200 && r.status < 300) { snprintf(why, cap, "%s", ""); return 0; }
    if (rc) snprintf(why, cap, "%s", err); else snprintf(why, cap, "the server answered with HTTP %d", r.status);
    fprintf(stderr, "direct: phone alert: %s\n", why);
    return -1;
}
static void pushed(int rc, const char *why)
{
    pthread_mutex_lock(&mu); sent.busy = 0; sent.seq++; sent.ok = !rc; sent.at = mono(); snprintf(sent.text, sizeof sent.text, "%s", why); pthread_mutex_unlock(&mu);
}

/* ---------------------------------------------------------------- telling: aloud, and on the phone */

struct alert { char id[24], text[200]; const char *priority; };
/* its own thread: SAY takes core_lock, which the detector holds as it tells, and the phone's server may be slow */
static void *alert_thread(void *arg)
{
    struct alert *a = arg; char why[160] = "", url[PHONE_MAX + 2]; int rc = -1;
    if (say) say(a->id, a->text);
    int phone = phone_url(url); memset(url, 0, sizeof url);
    for (int i = 0; phone && rc && i < 3; i++) { if (i) sleep(i == 1 ? 5 : 30); rc = push(a->text, a->priority, why, sizeof why); }
    if (phone) pushed(rc, why);
    free(a);
    return NULL;
}
static void tell(const char *id, const char *text, const char *priority)
{
    struct alert *a = calloc(1, sizeof *a); pthread_t t;
    if (a) { snprintf(a->id, sizeof a->id, SENSE_ALERT "%s", id); snprintf(a->text, sizeof a->text, "%s", text); a->priority = priority; }
    if (!a || pthread_create(&t, NULL, alert_thread, a)) { free(a); fprintf(stderr, "direct: an alert could not be told\n"); return; }
    pthread_detach(t);
}

/* ---------------------------------------------------------------- sounds */

/* the two that are told unasked.  "may have": the detector is mistaken now and then, and nothing checks it here */
static const struct { const char *event, *id, *text, *priority; } alarms[] = {
    { "smoke_or_co_alarm", "smoke", "I may have heard a smoke or carbon monoxide alarm. Please check.", "urgent" },
    { "glass_break", "glass", "I may have heard glass breaking. Please check.", "high" },
};
#define ALARMS (sizeof alarms / sizeof *alarms)
static time_t quiet_until[ALARMS];          /* mu */

void sense_heard(const char *event)
{
    time_t now = mono(); int due = -1, i = 0;
    pthread_mutex_lock(&mu);
    while (i < nheard && strcmp(heard[i].event, event)) i++;            /* (the newest of its kind) */
    int times = i < nheard && now - heard[i].last < SAME_S ? heard[i].times + 1 : 1;
    if (times == 1) { if (nheard < HEARD_MAX) nheard++; i = nheard - 1; }       /* a new line, for the oldest when full */
    memmove(heard + 1, heard, sizeof *heard * (size_t)i);
    heard[0].event = event; heard[0].times = times; heard[0].last = now;        /* (EVENT is one of core_sound_events, which stay) */
    for (size_t k = 0; k < ALARMS; k++) if (!strcmp(alarms[k].event, event) && now >= quiet_until[k]) { quiet_until[k] = now + AGAIN_S; due = (int)k; }
    pthread_mutex_unlock(&mu);
    LOGT(LOG_REQUESTS, "direct: heard: %s\n", event);
    if (due >= 0) tell(alarms[due].id, alarms[due].text, alarms[due].priority);
}

/* ---------------------------------------------------------------- motion */

static int way_there(int w) { return w == BY_WIFI ? wifimotion_present() : ultrasound_present(); }
static int way_on(int w) { return w == BY_WIFI ? wifimotion_enable(-1) : ultrasound_enable(-1); }
static int way_now(int w) { return w == BY_WIFI ? wifimotion_motion() : ultrasound_motion(); }

static void motion_changed(int w)           /* that sensor's thread, no locks held */
{
    time_t now = mono(); int m = way_now(w), on = way_on(w), asked = 0;
    pthread_mutex_lock(&mu);
    if (moved[w].was < 0 && m >= 0) moved[w].since = now;
    if (m == 1 && moved[w].was != 1) { moved[w].any = 1; moved[w].last = now; }
    else if (m != 1 && moved[w].was == 1) {                 /* still again: the last movement was before the hold */
        time_t end = now - (w == BY_WIFI ? WIFI_HOLD_S : 0);
        if (end > moved[w].last) moved[w].last = end;
    }
    if (!on) moved[w].any = 0;                              /* switched off: forgotten */
    if (m == 1 && moved[w].was != 1 && now >= notify.from && now < notify.until) { asked = 1; notify.until = 0; }
    moved[w].was = m;
    pthread_mutex_unlock(&mu);
    if (asked) tell("motion", "You asked me to tell you when something moves: I just noticed movement.", "default");
}
static void wifi_moved(void) { motion_changed(BY_WIFI); }
static void ultrasound_moved(void) { motion_changed(BY_ULTRASOUND); }

void sense_start(void (*how)(const char *id, const char *text))
{
    say = how; atomic_store(&running, 1);
    /* each has its thread from here on and does nothing while its setting is off */
    wifimotion_start(wifi_moved); ultrasound_start(ultrasound_moved); ambtemp_start(NULL);
}

/* ---------------------------------------------------------------- the AIs' tools */

static void no(struct buf *b, const char *why) { puts_(b, "{\"error\":"); put_json(b, why); puts_(b, "}"); }
static const char *ago(time_t s, char out[40])
{
    if (s < 10) snprintf(out, 40, "just now");
    else if (s < 120) snprintf(out, 40, "%ld seconds ago", (long)s);
    else if (s < 7200) snprintf(out, 40, "%ld minutes ago", (long)s / 60);
    else snprintf(out, 40, "%ld hours ago", (long)s / 3600);
    return out;
}
#define ABSENT "{\"state\":\"this model of Echo does not have it\"}"
static void switched_off(struct buf *b, const char *setting, const char *more)
{
    puts_(b, "{\"state\":\"switched off"); puts_(b, more); puts_(b, "\",\"to_switch_on\":\""); puts_(b, setting); puts_(b, ", under Senses on the AI page of the speaker's settings page\"}");
}
static const char *wifi_word(int dbm) { return dbm >= -65 ? "good" : dbm >= -75 ? "fair" : "weak"; }
static const char *light_word(float lux) { return lux < 5 ? "dark" : lux < 100 ? "dim" : lux < 1000 ? "lit" : "bright as daylight"; }
static void forget_off(void) { if (!core_sound(-1)) nheard = 0; }       /* mu; switched off: what was heard goes too */

static void room_motion(struct buf *b, int w, int muted)
{
    char t[40]; time_t now = mono(); int m = way_there(w) && way_on(w) ? way_now(w) : -1;
    if (!way_there(w)) { puts_(b, ABSENT); return; }
    if (!way_on(w)) { switched_off(b, w == BY_WIFI ? "Wi-Fi motion" : "Ultrasound motion", ""); return; }
    if (m < 0) { puts_(b, w == BY_ULTRASOUND && muted ? "{\"state\":\"it cannot tell while the microphones are off\"}" : "{\"state\":\"switched on, but it has no readings yet\"}"); return; }
    pthread_mutex_lock(&mu);
    int any = moved[w].any; time_t last = moved[w].last, since = moved[w].since;
    pthread_mutex_unlock(&mu);
    if (m) puts_(b, "{\"state\":\"something moves now, or did in the last half minute\"}");
    else if (any) putf(b, "{\"state\":\"nothing moves\",\"last_moved\":\"%s\"}", ago(now - last, t));
    else putf(b, "{\"state\":\"nothing moves\",\"last_moved\":\"not since it began to watch, %s\"}", ago(now - since, t));
}
void sense_room(struct buf *b)
{
    float lux = core_lux(), c; int dbm = wifirssi_read(); char t[40]; time_t now = mono();
    pthread_mutex_lock(&core_lock); int muted = core_muted(); pthread_mutex_unlock(&core_lock);
    puts_(b, "{\"light\":");
    if (isnan(lux)) puts_(b, "{\"state\":\"no light sensor answers\"}"); else putf(b, "{\"lux\":%.0f,\"looks\":\"%s\"}", (double)lux, light_word(lux));
    puts_(b, ",\"wifi_motion\":"); room_motion(b, BY_WIFI, muted);
    puts_(b, ",\"ultrasound_motion\":"); room_motion(b, BY_ULTRASOUND, muted);
    puts_(b, ",\"sounds\":");
    if (sound_model() == SOUND_NONE) puts_(b, "{\"state\":\"its sound model is not on this Echo\"}");
    else if (!core_sound(-1)) { pthread_mutex_lock(&mu); forget_off(); pthread_mutex_unlock(&mu); switched_off(b, "Sound detection", core_sound_failed() ? ": its model did not load" : ""); }
    else {
        puts_(b, muted ? "{\"state\":\"it hears nothing while the microphones are off\"" : "{\"state\":\"listening\"");
        pthread_mutex_lock(&mu);
        puts_(b, nheard ? ",\"last_heard\":[" : ",\"last_heard\":\"none of its sounds since the speaker started\"");
        for (int i = 0; i < nheard; i++) putf(b, "%s{\"sound\":\"%s\",\"when\":\"%s\",\"times\":%d}", i ? "," : "", heard[i].event, ago(now - heard[i].last, t), heard[i].times);
        puts_(b, nheard ? "]}" : "}");
        pthread_mutex_unlock(&mu);
    }
    puts_(b, ",\"temperature\":");
    if (!ambtemp_present()) puts_(b, ABSENT);
    else if (!ambtemp_enable(-1)) switched_off(b, "Temperature", "");
    else if (isnan(c = ambtemp_celsius())) puts_(b, "{\"state\":\"switched on, but it has no reading yet\"}");
    else putf(b, "{\"celsius\":%.1f}", (double)c);
    puts_(b, ",\"wifi_signal\":");
    if (dbm == WIFIRSSI_UNKNOWN) puts_(b, "{\"state\":\"unknown\"}"); else putf(b, "{\"dbm\":%d,\"is\":\"%s\"}", dbm, wifi_word(dbm));
    puts_(b, "}");
}

/* Once, for the next movement that begins: the one who asks still moves, so the watch starts a little later.  Kept in
 * memory only: a restart ends it, and the AI is told so */
void sense_notify(const struct json *j, int a, struct buf *b)
{
    long long h = json_int(j, json_get(j, a, "hours"), 8), after = json_int(j, json_get(j, a, "after_minutes"), 2); char url[PHONE_MAX + 2];
    int on = 0, ready = 0;
    for (int w = 0; w < WAYS; w++) if (way_there(w) && way_on(w)) { on = 1; ready |= way_now(w) >= 0; }
    if (h == 0) { pthread_mutex_lock(&mu); int was = notify.until > mono(); notify.until = 0; pthread_mutex_unlock(&mu); puts_(b, was ? "{\"stopped\":true}" : "{\"stopped\":true,\"note\":\"it was not watching\"}"); return; }
    if (h < 0 || h > 24 || after < 0 || after > 120) { no(b, "hours must be 1 to 24, or 0 to stop, and after_minutes 0 to 120"); return; }
    if (!on) { no(b, "no motion sensor is on: Wi-Fi motion can be switched on under Senses on the AI page of the speaker's settings page"); return; }
    if (!ready) { no(b, "the motion sensor has no readings yet: try again in a minute"); return; }
    int phone = phone_url(url); memset(url, 0, sizeof url);
    pthread_mutex_lock(&mu); notify.from = mono() + (time_t)after * 60; notify.until = notify.from + (time_t)h * 3600; pthread_mutex_unlock(&mu);
    putf(b, "{\"watching\":true,\"starts_in_minutes\":%lld,\"for_hours\":%lld,\"tells\":\"once, %s\",\"note\":\"a restart of the speaker ends it\"}", after, h, phone ? "aloud here and on the phone" : "aloud here only");
}

/* ---------------------------------------------------------------- the settings page */

static void put_way(struct buf *b, int w)
{
    int there = way_there(w), on = there && way_on(w); time_t now = mono();
    pthread_mutex_lock(&mu); int any = moved[w].any; time_t last = moved[w].last; pthread_mutex_unlock(&mu);
    putf(b, "{\"have\":%s,\"on\":%s,\"now\":%d,\"ago_s\":%ld}", there ? "true" : "false", on ? "true" : "false", on ? way_now(w) : -1, on && any ? (long)(now - last) : -1L);
}
void sense_status(struct buf *b)
{
    float lux = core_lux(), c = ambtemp_present() ? ambtemp_celsius() : NAN; int dbm = wifirssi_read(); char url[PHONE_MAX + 2], t[24]; time_t now = mono();
    pthread_mutex_lock(&core_lock); int muted = core_muted(); pthread_mutex_unlock(&core_lock);
    putf(b, "{\"running\":%s,\"muted\":%s,\"light\":", atomic_load(&running) ? "true" : "false", muted ? "true" : "false");
    if (isnan(lux)) puts_(b, "null"); else putf(b, "{\"lux\":%.0f,\"looks\":\"%s\"}", (double)lux, light_word(lux));
    puts_(b, ",\"wifi_motion\":"); put_way(b, BY_WIFI); puts_(b, ",\"ultrasound_motion\":"); put_way(b, BY_ULTRASOUND);
    putf(b, ",\"sound\":{\"have\":%s,\"on\":%s,\"failed\":%s,\"heard\":[", sound_model() != SOUND_NONE ? "true" : "false", core_sound(-1) ? "true" : "false", core_sound_failed() ? "true" : "false");
    pthread_mutex_lock(&mu);
    forget_off();
    for (int i = 0; i < nheard; i++) putf(b, "%s{\"what\":\"%s\",\"ago_s\":%ld,\"times\":%d}", i ? "," : "", heard[i].event, (long)(now - heard[i].last), heard[i].times);
    pthread_mutex_unlock(&mu);
    if (isnan(c)) snprintf(t, sizeof t, "null"); else snprintf(t, sizeof t, "%.1f", (double)c);
    putf(b, "]},\"temperature\":{\"have\":%s,\"on\":%s,\"c\":%s},\"wifi\":", ambtemp_present() ? "true" : "false", ambtemp_present() && ambtemp_enable(-1) ? "true" : "false", t);
    if (dbm == WIFIRSSI_UNKNOWN) puts_(b, "null"); else putf(b, "{\"dbm\":%d,\"is\":\"%s\"}", dbm, wifi_word(dbm));
    int set = phone_url(url); char *h = set ? strstr(url, "://") : NULL;
    if (h) h[3 + strcspn(h + 3, "/?")] = 0;                 /* the server's name alone: what follows is the secret */
    puts_(b, set ? ",\"phone\":{\"set\":true,\"goes_to\":" : ",\"phone\":{\"set\":false,\"goes_to\":"); put_json(b, h ? url : ""); memset(url, 0, sizeof url);
    pthread_mutex_lock(&mu);
    if (!sent.seq && !sent.busy) puts_(b, ",\"last\":null}}");
    else {
        putf(b, ",\"last\":{\"seq\":%d,\"busy\":%s,\"ok\":%s,\"ago_s\":%ld,\"text\":", sent.seq, sent.busy ? "true" : "false", sent.ok ? "true" : "false", sent.seq ? (long)(now - sent.at) : 0L);
        put_json(b, sent.text); puts_(b, "}}}");
    }
    pthread_mutex_unlock(&mu);
}

int sense_save(const char *text, char *err, size_t cap)
{
    struct json j = { 0 }; char url[PHONE_MAX * 2] = "", p[300]; int t, rc = -1; const char *h, *path;
    if (json_parse(&j, text, strlen(text)) || json_type(&j, t = json_get(&j, 0, "phone")) != J_STR) { snprintf(err, cap, "not understood"); goto out; }
    json_str(&j, t, url, sizeof url);
    phone_path(p, sizeof p);
    if (!url[0]) {
        if (unlink(p) && errno != ENOENT) snprintf(err, cap, "could not be removed: %s", strerror(errno)); else rc = 0;
    } else {
        for (const char *c = url; *c; c++) if ((unsigned char)*c < 0x21 || (unsigned char)*c > 0x7e || *c == '@' || *c == '#') { snprintf(err, cap, "that is not an address the Echo can use"); goto out; }
        h = !strncmp(url, "https://", 8) ? url + 8 : !strncmp(url, "http://", 7) ? url + 7 : NULL;
        if (!h) { snprintf(err, cap, "the address must start with https:// or http://"); goto out; }
        if (h == url + 7 && !direct_home_url(url)) { snprintf(err, cap, "an address outside your home network must start with https://, so that nobody on the way can read it"); goto out; }
        path = strchr(h, '/');
        if (path == h || !path || !path[1]) { snprintf(err, cap, "the address needs its topic, as in https://ntfy.sh/a-long-word-only-you-know"); goto out; }
        size_t n = strlen(url);
        if (n >= PHONE_MAX) { snprintf(err, cap, "the address is too long"); goto out; }
        url[n] = '\n';
        if (statefile_write(p, 0600, url, n + 1)) snprintf(err, cap, "could not be saved: %s", strerror(errno)); else rc = 0;
    }
    if (!rc) { pthread_mutex_lock(&mu); if (!sent.busy) memset(&sent, 0, sizeof sent); pthread_mutex_unlock(&mu); fprintf(stderr, "direct: phone alerts %s\n", url[0] ? "set up" : "off"); }
out:
    memset(url, 0, sizeof url); json_free(&j);
    return rc;
}

static void *try_thread(void *arg)
{
    char why[160]; (void)arg;
    int rc = push("A test from your Echo: phone alerts work.", "default", why, sizeof why);
    pushed(rc, why);
    return NULL;
}
int sense_try(void)
{
    char url[PHONE_MAX + 2]; pthread_t t; int rc = -1, set = phone_url(url); memset(url, 0, sizeof url);
    pthread_mutex_lock(&mu);
    if (set && !sent.busy && !pthread_create(&t, NULL, try_thread, NULL)) { pthread_detach(t); sent.busy = 1; rc = 0; }
    pthread_mutex_unlock(&mu);
    return rc;
}
