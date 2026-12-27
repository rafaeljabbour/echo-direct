/* The user's phone: a text POSTed to one address (state/direct-phone), as ntfy (https://ntfy.sh, or a server of the user's own)
 * takes it.  What the Echo notices by itself (direct_sense.c), the AIs and the settings page all send through phone_send.
 *
 * ntfy alone, and no table of services: it needs no account and no other computer, as direct mode does.  Most homes with Home
 * Assistant have its phone app, and reach it through that: a script that notifies, among the tools it lends (docs/direct.md).
 *
 * The address is a secret (whoever knows it reads along): it is in no log line and no answer.  Something an AI read could talk
 * it into sending a text, but only here: the address is the user's and no tool can change it, so nothing gets to a stranger.  What is
 * left is a text with a misleading link, which the user sees before it is opened.
 *
 * mu is a leaf: no other lock is taken and nothing called out under it. */
#include "direct_phone.h"
#include "direct_own.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "core.h"
#include "direct.h"
#include "hash.h"
#include "http.h"
#include "statefile.h"
#include "web.h"
#include "../third_party/monocypher.h"

#define ADDRESS 400
/* docs.ntfy.sh/publish, "Limitations": a longer text becomes a file to download, and a title may have 1 kB */
#define TEXT 4096
#define TITLE 200
#define LINK 1000

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static struct { int any, busy, ok; char why[200]; time_t at; } last;    /* mu; how the last text did; busy: a test is under way */

static time_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

static void path_of(char *out, size_t cap)
{
    const char *d = getenv("HASSMIC_STATE");
    snprintf(out, cap, "%s/direct-phone", d ? d : "/data/local/hassmic/state");
}
static int address(char out[ADDRESS + 2])   /* 1: there is one */
{
    char p[300]; FILE *f; path_of(p, sizeof p); out[0] = 0;
    if ((f = fopen(p, "r"))) { if (!fgets(out, ADDRESS + 2, f)) out[0] = 0; fclose(f); }
    out[strcspn(out, "\r\n")] = 0;
    return out[0] != 0;
}
int phone_set(void) { char url[ADDRESS + 2]; int is = address(url); crypto_wipe(url, sizeof url); return is; }
int phone_unset(void) { return !phone_set(); }

/* ---------------------------------------------------------------- sending */

/* A header has ASCII alone: TEXT as it is, else as RFC 2047 has it, which ntfy reads */
static void header(char *out, size_t cap, const char *name, const char *text)
{
    char b64[TITLE * 4 / 3 + 8]; int plain = !strstr(text, "=?");
    for (const char *c = text; *c; c++) plain &= (unsigned char)*c >= 0x20 && (unsigned char)*c < 0x7f;
    if (!plain) b64_encode(text, strlen(text), b64, 0, 1);
    snprintf(out, cap, plain ? "%s: %s" : "%s: =?UTF-8?B?%s?=", name, plain ? text : b64);
}
/* http_run's: the server answers with a page to look at, so nothing there takes texts (a login in front of it, a wrong address) */
static void field(void *arg, const char *name, const char *value) { if (!strcasecmp(name, "Content-Type") && !strncasecmp(value, "text/html", 9)) *(int *)arg = 1; }
static int ignore(void *arg, const void *d, size_t n) { (void)arg; (void)d; (void)n; return 0; }
static const char *refused(int status)
{
    return status == 401 || status == 403 ? "the phone's server refuses it: the topic is protected, and the access token is missing or wrong"
        : status == 404 ? "the phone's server knows no such address"
        : status == 413 ? "it is too long for the phone's server"
        : status == 429 ? "the phone's server has had too many texts from here, try again later"
        : status >= 300 && status <= 399 ? "the address leads somewhere else, so nothing there takes texts"
        : status >= 500 ? "the phone's server has trouble of its own" : NULL;
}
int phone_send(const struct phone_text *t, const struct limit *l, char *why, size_t cap)
{
    char url[ADDRESS + 2], title[TITLE * 4 / 3 + 40], prio[40], click[LINK + 8] = "", err[200] = ""; int page = 0, n = 0, rc; const char *no; why[0] = 0;
    if (!address(url)) { snprintf(why, cap, "no phone is set up"); return -1; }
    header(title, sizeof title, "Title", t->title && t->title[0] ? t->title : "Echo");
    snprintf(prio, sizeof prio, "Priority: %s", t->priority ? t->priority : "default");
    const char *hdr[5] = { "Content-Type: text/plain; charset=utf-8" }; hdr[++n] = title; hdr[++n] = prio;
    if (t->link && t->link[0]) { snprintf(click, sizeof click, "Click: %s", t->link); hdr[++n] = click; }
    struct http r = { .url = url, .headers = hdr, .body = t->text, .body_len = strlen(t->text), .agent = "hassmic", .verify = 1, .connect_s = 8, .total_s = limit_s(limit_end(l, 20000)),
                      .stop = l ? l->stop : NULL, .data = ignore, .field = field, .arg = &page };
    rc = http_run(&r, err, sizeof err);
    crypto_wipe(url, sizeof url);
    if (rc) snprintf(why, cap, r.sent ? "no answer came, so it may have arrived or not (%s)" : "the phone's server could not be reached (%s)", rc == HTTP_CANCELLED ? "interrupted" : err);
    else if ((no = refused(r.status))) snprintf(why, cap, "%s", no);
    else if (r.status < 200 || r.status > 299) snprintf(why, cap, "the phone's server did not take it (HTTP %d)", r.status);
    else if (page) snprintf(why, cap, "the address is a web page, so nothing there takes texts");
    rc = why[0] ? -1 : 0;
    if (rc) fprintf(stderr, "direct: phone: %s; HTTP %d\n", why, r.status);
    pthread_mutex_lock(&mu); last.any = 1; last.ok = !rc; last.at = mono(); snprintf(last.why, sizeof last.why, "%s", why); pthread_mutex_unlock(&mu);
    return rc;
}

/* ---------------------------------------------------------------- what the Echo tells by itself */

void phone_tell(const char *text, const char *title, const char *priority)
{
    char why[200]; int rc = -1;
    for (int i = 0; phone_set() && rc && i < 3; i++) { if (i) sleep(i == 1 ? 5 : 30); rc = phone_send(&(struct phone_text){ .text = text, .title = title, .priority = priority }, NULL, why, sizeof why); }
}
/* A ring that nobody stopped, where the user wants to know (state/direct-phone-rings is there) */
static void rings_path(char *out, size_t cap) { size_t n; path_of(out, cap); n = strlen(out); snprintf(out + n, cap - n, "-rings"); }
static int rings_on(void) { char p[320]; rings_path(p, sizeof p); return !access(p, F_OK); }
static void *rang_thread(void *text) { char room[96]; web_note(room, sizeof room); phone_tell(text, room[0] ? room : core_name, "high"); free(text); return NULL; }
void phone_rang_out(const char *names)
{
    pthread_t t; char *text;
    if (!rings_on() || !phone_set() || !(text = malloc(OWN_MAX))) return;
    own_say(text, OWN_MAX, OWN_RANG_OUT, names, NULL);
    if (pthread_create(&t, NULL, rang_thread, text)) free(text); else pthread_detach(t);
}
int phone_rings(int want)
{
    char p[320]; rings_path(p, sizeof p);
    return want ? statefile_write(p, 0600, "on\n", 3) : unlink(p) && errno != ENOENT ? -1 : 0;
}

/* ---------------------------------------------------------------- the AIs' tools */

static void no(struct buf *b, const char *why) { puts_(b, "{\"error\":"); put_json(b, why); puts_(b, "}"); }
/* A web address as an AI writes it: letters beyond ASCII and spaces are written as %XX.  "": not one, or too long */
static void link_of(const char *s, char out[LINK])
{
    size_t n = 0;
    if (strncmp(s, "https://", 8) && strncmp(s, "http://", 7)) { out[0] = 0; return; }
    for (; *s && n + 4 < LINK; s++) if ((unsigned char)*s > 0x20 && (unsigned char)*s < 0x7f) out[n++] = *s; else n += (size_t)snprintf(out + n, 4, "%%%02X", (unsigned char)*s);
    out[*s ? 0 : n] = 0;
}
void phone_tool(const struct json *j, int a, const struct limit *l, struct buf *b)
{
    char what[12], ring[OWN_MAX], text[TEXT + 8], title[TITLE + 8], raw[LINK], link[LINK] = "", why[300], told[340]; int rings, rc;
    json_str(j, json_get(j, a, "do"), what, sizeof what); json_lines(j, json_get(j, a, "text"), text, sizeof text);
    json_str(j, json_get(j, a, "title"), title, sizeof title); json_str(j, json_get(j, a, "link"), raw, sizeof raw);
    rings = !strcmp(what, "ring");
    if (!rings && strcmp(what, "send")) { no(b, "do is send or ring"); return; }
    if (!rings) {
        if (!text[strspn(text, " \n")]) { no(b, "not sent: there is no text"); return; }
        if (strlen(text) > TEXT) { no(b, "not sent: the text is too long, at most 4000 letters fit. Leave something out, or send it in parts"); return; }
        if (strlen(title) > TITLE) { no(b, "not sent: the title is too long, a few words are enough"); return; }
        if (raw[0]) { link_of(raw, link); if (!link[0]) { no(b, "not sent: link is one whole web address that starts with https://"); return; } }
    }
    rc = phone_send(rings ? &(struct phone_text){ .text = own_say(ring, sizeof ring, OWN_PHONE_RING, NULL, NULL), .priority = "urgent" } : &(struct phone_text){ .text = text, .title = title, .link = link }, l, why, sizeof why);
    if (rc) { snprintf(told, sizeof told, "%s%s", strncmp(why, "no answer", 9) ? "not sent: " : "", why); no(b, told); }
    else puts_(b, rings ? "{\"sent\":true,\"note\":\"It rings as soon as the phone gets it. A muted phone stays silent, unless that was allowed in the settings of its ntfy app.\"}" : "{\"sent\":true}");
}
void phone_setup_tool(struct buf *b)
{
    puts_(b, "{\"error\":\"nothing was sent: no phone is set up\",\"to_set_it_up\":\"On the speaker's settings page: AI, then Your phone, then Set up. It takes a minute and the free app ntfy, for iPhone and Android\"}");
}

/* ---------------------------------------------------------------- the settings page */

void phone_status(struct buf *b)
{
    char url[ADDRESS + 2]; int set = address(url); char *h = set ? strstr(url, "://") : NULL;
    if (h) h[3 + strcspn(h + 3, "/?")] = 0;                 /* the server's name alone: what follows is the secret */
    puts_(b, set ? "{\"set\":true,\"goes_to\":" : "{\"set\":false,\"goes_to\":"); put_json(b, h ? url : ""); crypto_wipe(url, sizeof url);
    puts_(b, rings_on() ? ",\"rings\":true" : ",\"rings\":false");
    pthread_mutex_lock(&mu);
    if (!last.any && !last.busy) puts_(b, ",\"last\":null}");
    else {
        putf(b, ",\"last\":{\"busy\":%s,\"ok\":%s,\"ago_s\":%ld,\"why\":", last.busy ? "true" : "false", last.ok ? "true" : "false", last.any ? (long)(mono() - last.at) : 0L);
        put_json(b, last.why); puts_(b, "}}");
    }
    pthread_mutex_unlock(&mu);
}
static int save(const struct json *j, int t, char *err, size_t cap)
{
    char url[ADDRESS * 2] = "", p[300]; int rc = -1; const char *h, *path;
    json_str(j, t, url, sizeof url);
    path_of(p, sizeof p);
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
        if (n >= ADDRESS) { snprintf(err, cap, "the address is too long"); goto out; }
        url[n] = '\n';
        if (statefile_write(p, 0600, url, n + 1)) snprintf(err, cap, "could not be saved: %s", strerror(errno)); else rc = 0;
    }
    if (!rc) { pthread_mutex_lock(&mu); int busy = last.busy; memset(&last, 0, sizeof last); last.busy = busy; pthread_mutex_unlock(&mu); fprintf(stderr, "direct: phone %s\n", url[0] ? "set up" : "removed"); }
out:
    crypto_wipe(url, sizeof url);
    return rc;
}
int phone_save(const char *text, char *err, size_t cap)
{
    struct json j = { 0 }; int t = json_parse(&j, text, strlen(text)) ? -1 : json_get(&j, 0, "phone"), rc = -1;
    if (json_type(&j, t) != J_STR) snprintf(err, cap, "not understood"); else rc = save(&j, t, err, cap);
    json_free(&j);
    return rc;
}
void phone_give(struct buf *b) { char url[ADDRESS + 2]; address(url); put_json(b, url); crypto_wipe(url, sizeof url); }
void phone_take(const struct json *j, int t) { char err[200]; if (json_type(j, t) == J_STR && j->t[t].end > j->t[t].start) save(j, t, err, sizeof err); }

static void *try_thread(void *rings)
{
    char why[300], text[OWN_MAX]; own_say(text, sizeof text, rings ? OWN_PHONE_RING : OWN_PHONE_WORKS, NULL, NULL);
    phone_send(&(struct phone_text){ .text = text, .priority = rings ? "urgent" : NULL }, NULL, why, sizeof why);
    pthread_mutex_lock(&mu); last.busy = 0; pthread_mutex_unlock(&mu);
    return NULL;
}
int phone_try(int rings)
{
    pthread_t t; int rc = -1, set = phone_set();
    pthread_mutex_lock(&mu);
    if (set && !last.busy && !pthread_create(&t, NULL, try_thread, rings ? &last : NULL)) { pthread_detach(t); last.busy = 1; rc = 0; }
    pthread_mutex_unlock(&mu);
    return rc;
}
