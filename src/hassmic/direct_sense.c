/* The Echo's own senses in direct mode: the light sensor, motion (Wi-Fi, ultrasound), sound detection, the room's
 * temperature and the Wi-Fi's strength, told to an AI that asks (room_sense), and what the Echo does by itself: it says
 * aloud that it heard a smoke alarm or breaking glass, and sends that to the phone (direct_phone.c), once one is set up.
 *
 * The sensors are the ones Home Assistant gets, with the same settings, off unless switched on.  All of it is worked
 * out on the Echo and kept in memory only: which sound and when, never audio.  It leaves the Echo when somebody asks an AI
 * about the room, and as a text to the phone where one is set up (docs/direct.md).
 *
 * mu is a leaf: no other lock is taken and nothing called out under it. */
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
#include "direct_phone.h"
#include "direct_sense.h"
#include "direct_tools.h"
#include "logread.h"
#include "sound.h"
#include "ultrasound.h"
#include "wifimotion.h"
#include "wifirssi.h"

#define SAME_S 120                          /* the same sound again so soon is the same event, counted */
#define AGAIN_S 300                         /* an alarm that goes on is told again after so long */
#define WIFI_HOLD_S 30                      /* wifimotion.h: "moving" lasts so long after the last movement */
#define HEARD_MAX 8

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static atomic_int running;

enum { BY_WIFI, BY_ULTRASOUND, WAYS };
static struct { int was, any; time_t since, last; } moved[WAYS] = { { .was = -1 }, { .was = -1 } };      /* mu; any: LAST is one */
static struct { const char *event; int times; time_t last; } heard[HEARD_MAX]; static int nheard;        /* mu; the newest first */
static struct { time_t from, until; } notify;                           /* mu; "tell me when something moves", until 0: nobody asked */

static time_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

/* ---------------------------------------------------------------- telling: aloud, and on the phone */

struct alert { char text[200]; const char *priority; };
/* its own thread: tools_say may wait for core_lock, which the detector holds as it tells, and the phone's server may be slow */
static void *alert_thread(void *arg)
{
    struct alert *a = arg; char why[160]; int rc = -1;
    if (atomic_load(&running)) tools_say(ITEM_ALERT, a->text);
    for (int i = 0; phone_set() && rc && i < 3; i++) { if (i) sleep(i == 1 ? 5 : 30); rc = phone_send(&(struct phone_text){ .text = a->text, .priority = a->priority }, NULL, why, sizeof why); }
    free(a);
    return NULL;
}
static void tell(const char *text, const char *priority)
{
    struct alert *a = calloc(1, sizeof *a); pthread_t t;
    if (a) { snprintf(a->text, sizeof a->text, "%s", text); a->priority = priority; }
    if (!a || pthread_create(&t, NULL, alert_thread, a)) { free(a); fprintf(stderr, "direct: an alert could not be told\n"); return; }
    pthread_detach(t);
}

/* ---------------------------------------------------------------- sounds */

/* the two that are told unasked.  "may have": the detector is mistaken now and then, and nothing checks it here */
static const struct { const char *event, *text, *priority; } alarms[] = {
    { "smoke_or_co_alarm", "I may have heard a smoke or carbon monoxide alarm. Please check.", "urgent" },
    { "glass_break", "I may have heard glass breaking. Please check.", "high" },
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
    if (due >= 0) tell(alarms[due].text, alarms[due].priority);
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
    if (asked) tell("You asked me to tell you when something moves: I just noticed movement.", "default");
}
static void wifi_moved(void) { motion_changed(BY_WIFI); }
static void ultrasound_moved(void) { motion_changed(BY_ULTRASOUND); }

void sense_start(void)
{
    atomic_store(&running, 1);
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
    long long h = json_int(j, json_get(j, a, "hours"), 8), after = json_int(j, json_get(j, a, "after_minutes"), 2);
    int on = 0, ready = 0;
    for (int w = 0; w < WAYS; w++) if (way_there(w) && way_on(w)) { on = 1; ready |= way_now(w) >= 0; }
    if (h == 0) { pthread_mutex_lock(&mu); int was = notify.until > mono(); notify.until = 0; pthread_mutex_unlock(&mu); puts_(b, was ? "{\"stopped\":true}" : "{\"stopped\":true,\"note\":\"it was not watching\"}"); return; }
    if (h < 0 || h > 24 || after < 0 || after > 120) { no(b, "hours must be 1 to 24, or 0 to stop, and after_minutes 0 to 120"); return; }
    if (!on) { no(b, "no motion sensor is on: Wi-Fi motion can be switched on under Senses on the AI page of the speaker's settings page"); return; }
    if (!ready) { no(b, "the motion sensor has no readings yet: try again in a minute"); return; }
    pthread_mutex_lock(&mu); notify.from = mono() + (time_t)after * 60; notify.until = notify.from + (time_t)h * 3600; pthread_mutex_unlock(&mu);
    putf(b, "{\"watching\":true,\"starts_in_minutes\":%lld,\"for_hours\":%lld,\"tells\":\"once, %s\",\"note\":\"a restart of the speaker ends it\"}", after, h, phone_set() ? "aloud here and on the phone" : "aloud here only");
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
    float lux = core_lux(), c = ambtemp_present() ? ambtemp_celsius() : NAN; int dbm = wifirssi_read(); char t[24]; time_t now = mono();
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
    puts_(b, "}");
}
