/* What the settings page asks of direct mode: POST /api/direct, a word or two and what they are about.  web.c has the login, opens
 * what is sealed and writes the answer, so a new kind of request is a function and a row here.
 *
 *   "save <hex>"      the settings as JSON, sealed (they hold keys); what it changed is tested.  "rev" as GET gave it; 409: something
 *                     else was saved since
 *   "test <what>"     listen, speak, an AI's number, live-<its number> or connection-<number>, in the background: GET has the outcome; calendar-<number>, before the answer
 *   "speech home" | "speech cloud" | "speech saved"   which speech service comes first
 *   "plan {...}"      a reminder or routine, as the AIs set one: "text", "at", "repeat", "carry_out"; with "alarm": true an alarm; with "number" and "kind" it changes that one, as change_timer does (direct_plans.c)
 *   "cancel <number>"   a timer, alarm, reminder or routine ("timers" of GET); 0: all
 *   "ring stop" | "ring snooze"   what rings now
 *   "remember <text>" | "forget <number>"   what the AIs are told with every question ("notes" of GET, direct_notes.c); 0: all
 *   "list ..."        what stands on the lists (direct_lists.c lists_page)
 *   "calendar add <hex>"   {title, url}, sealed as "save" is; read before it is kept (direct_calendar.c) | "calendar remove <title>"
 *   "trust <host:port> <fingerprint>" | "untrust <host:port>"   the certificate a server at home showed last ("certs" of GET, trust.h)
 *   "update look" | "update install"   the newest version on the channel "Online updates" (update.c): "update" of GET has how it goes
 *   "disconnect"      the phones connected by Bluetooth let go (a2dp_leave_now)
 *   "copy"            all that "save" sets goes to the other Echos of the network, sealed -> peers_give()
 *   "wake <id>"       the wake word ("wake" of GET)
 *   "pairing"         this Echo's Sendspin pairing token, for Music Assistant, as a secret; direct mode only: with Home Assistant that
 *                     hands it over (proto_esphome.c)
 *   "learn on" | "learn off"   the AI keeps facts by itself once a conversation is over ("learns")
 *   "past on" | "past off" | "past forget"   questions and answers are kept to be looked up (direct_past.c, "past"); off deletes them
 *   "serve on" | "serve off"   other programs may use the Echo (direct_serve.c); on: the token, as a secret
 *   "serve code"      a program connects itself with it, once and soon ("connect" there): as a secret; it switches "serve" on
 *   "serve forget <name>"   one that did ("programs" of GET) is let go, its connection with it
 *   "connect direct" | "connect ha"   how the Echo answers; it starts again */
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "a2dp.h"
#include "ai.h"
#include "clock.h"
#include "core.h"
#include "direct.h"
#include "direct_ask.h"
#include "direct_buf.h"
#include "direct_calendar.h"
#include "direct_catalog.h"
#include "direct_conf.h"
#include "direct_fault.h"
#include "direct_health.h"
#include "direct_limit.h"
#include "direct_lists.h"
#include "direct_mcp.h"
#include "direct_models.h"
#include "direct_notes.h"
#include "direct_past.h"
#include "direct_peers.h"
#include "direct_plans.h"
#include "direct_run.h"
#include "direct_serve.h"
#include "direct_trust.h"
#include "direct_usage.h"
#include "json.h"
#include "live.h"
#include "sendspin.h"
#include "settings.h"
#include "sntp.h"
#include "speech.h"
#include "statefile.h"
#include "update.h"
#include "../third_party/monocypher.h"

/* ---------------------------------------------------------------- what is saved (direct.json) */

static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;
#define NAMES_MAX 8
#define VOICES_MAX 4                        /* an AI's own ones: speaking has two services */

static int fresh_id(char id[17])            /* a word nothing had before: 0, or -1 */
{
    uint8_t r[8]; FILE *f = fopen("/dev/urandom", "rb"); int ok = f && fread(r, sizeof r, 1, f) == 1;
    if (f) fclose(f);
    for (int i = 0; ok && i < 8; i++) snprintf(id + 2 * i, 3, "%02x", r[i]);
    return ok ? 0 : -1;
}

/* What all entries have, from J's OBJ into B: address and model.  A key typed for all that goes to its service is left to
 * put_keys; one of its own ("own": true with a key just typed, else its label) goes into OWN (NULL: there is no such thing
 * here), as "keys" has them.  0, or -1 and why in ERR */
static int put_service(struct buf *b, const struct json *j, int obj, const char *who, struct buf *own, char *err, size_t cap)
{
    char url[256], model[100], key[KEY_MAX], label[20] = ""; int mine = json_get(j, obj, "own"), typed;
    if (conf_take(j, obj, "url", 1, url, sizeof url) || (url[0] && strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) || strpbrk(url, "@?#")) {
        snprintf(err, cap, "%s: the address must start with https:// or http://", who); return -1; }
    if (!strncmp(url, "http://", 7) && !direct_home_url(url)) {     /* (as a calendar's and the phone's: direct_calendar.c, direct_phone.c) */
        snprintf(err, cap, "%s: an address outside your home network must start with https://, or everybody on the way could read the key and what is said", who); return -1; }
    if (conf_take(j, obj, "model", 1, model, sizeof model)) { snprintf(err, cap, "%s: that is not a model's name", who); return -1; }
    if (conf_take(j, obj, "key", 1, key, KEY_MAX)) { snprintf(err, cap, "%s: that is not a key", who); return -1; }
    if (url[0]) put_pair(b, "url", url);
    if (model[0]) put_pair(b, "model", model);
    if (!own || mine < 0) return 0;
    service_url(j, obj, url, sizeof url); typed = key[0] != 0;
    if (typed ? fresh_id(label) : conf_take(j, obj, "own", 1, label, sizeof label) || (!own_key(j, label, url, key, sizeof key) && !own_key(&conf, label, url, key, sizeof key))) {
        snprintf(err, cap, "%s: its own key has to be typed again", who); return -1; }
    put_pair(b, "own", label);
    puts_(own, ",{\"url\":"); put_json(own, url); put_pair(own, "own", label); put_pair(own, "key", key); puts_(own, "}");
    crypto_wipe(key, sizeof key);
    return 0;
}

/* The keys of all that J uses: the one it brings, else the one the Echo has for that address, and OWN.  Others are forgotten */
static void put_keys(struct buf *b, const struct json *j, const struct buf *own)
{
    char url[256], had[256], key[KEY_MAX]; struct use u[USES]; int n = 0, k = 0, all = conf_uses(j, u);
    for (int i = 0; i < all; i++) if (json_get(j, u[i].o, "own") < 0) u[n++] = u[i];
    puts_(b, ",\"keys\":[");
    for (int i = 0, old; i < n; i++) {
        service_url(j, u[i].o, url, sizeof url);
        for (old = 0; old < i && strcmp(service_url(j, u[old].o, had, sizeof had), url); ) old++;
        if (old < i || (!key_at(j, url, key, sizeof key) && !key_at(&conf, url, key, sizeof key))) continue;
        puts_(b, k++ ? ",{\"url\":" : "{\"url\":"); put_json(b, url); put_pair(b, "key", key); puts_(b, "}");
    }
    if (own->n) put(b, own->p + !k, own->n - !k);
    b->bad |= own->bad;
    puts_(b, "]");
    crypto_wipe(key, sizeof key);
}

/* An AI's live conversations, for WHO: kept while they are switched off too.  *WAKES: AIs with a wake word of their own */
static int put_live(struct buf *b, const struct json *j, int l, const char *who, const char *api, int *wakes, char *err, size_t cap)
{
    static const char *const key[] = { "service", "model", "voice", "wake" }; char v[4][100]; int on = json_bool(j, json_get(j, l, "on"), 0);
    for (int i = 0; i < 4; i++) if (conf_take(j, l, key[i], 1, v[i], i == 1 ? 100 : 64)) { snprintf(err, cap, "%s: that is not a live %s", who, i == 3 ? "wake word" : key[i]); return -1; }
    if (!strcmp(api, "anthropic") || !live_named(v[0])) { snprintf(err, cap, "%s cannot talk live", who); return -1; }
    if (on && v[3][0] && ++*wakes > 1) { snprintf(err, cap, "only one AI can have a wake word of its own"); return -1; }
    puts_(b, on ? ",\"live\":{\"on\":true" : ",\"live\":{\"on\":false");
    puts_(b, json_bool(j, json_get(j, l, "always"), 0) ? ",\"always\":true" : ",\"always\":false");
    for (int i = 0; i < 4; i++) if (v[i][0]) put_pair(b, key[i], v[i]);
    puts_(b, "}");
    return 0;
}

/* An AI's own voices, for WHO: { address of a service that speaks: voice } */
static int put_voices(struct buf *b, const struct json *j, int o, const char *who, char *err, size_t cap)
{
    char at[256], voice[64]; int n = 0;
    if (json_type(j, o) != J_OBJ) return 0;
    for (int k = json_first(j, o); k >= 0; k = json_next(j, o, json_next(j, o, k))) {
        if (n == VOICES_MAX || j->t[k].end - j->t[k].start >= (int)sizeof at || !json_str(j, k, at, sizeof at) || strncmp(at, "http", 4) || conf_take(j, o, at, 1, voice, sizeof voice)) { snprintf(err, cap, "%s: that is not a voice", who); return -1; }
        if (!voice[0]) continue;
        puts_(b, n++ ? "," : ",\"voices\":{"); put_json(b, at); puts_(b, ":"); put_json(b, voice);
    }
    if (n) puts_(b, "}");
    return 0;
}

/* every route's names so far, to find one given twice */
static int put_route(struct buf *b, const struct json *j, int r, struct buf *own, char names[][64], int *nn, int *wakes, char *err, size_t cap)
{
    char title[80], api[16], effort[16]; int k = 0;
    if (conf_take(j, r, "title", 0, title, sizeof title) || !title[0]) { snprintf(err, cap, "every AI needs a title of at most 79 letters"); return -1; }
    if (conf_take(j, r, "api", 1, api, sizeof api) || (strcmp(api, "anthropic") && strcmp(api, "openai"))) { snprintf(err, cap, "%s: unknown kind of service", title); return -1; }
    if (conf_take(j, r, "effort", 1, effort, sizeof effort)) { snprintf(err, cap, "%s: unknown effort", title); return -1; }
    if (json_get(j, r, "model") < 0 || !j->t[json_get(j, r, "model")].end || json_streq(j, json_get(j, r, "model"), "")) { snprintf(err, cap, "%s: which model?", title); return -1; }
    puts_(b, "{\"title\":"); put_json(b, title); put_pair(b, "api", api);
    if (effort[0]) put_pair(b, "effort", effort);
    if (put_service(b, j, r, title, own, err, cap)) return -1;
    if (json_type(j, json_get(j, r, "live")) == J_OBJ && put_live(b, j, json_get(j, r, "live"), title, api, wakes, err, cap)) return -1;
    if (put_voices(b, j, json_get(j, r, "voices"), title, err, cap)) return -1;
    puts_(b, ",\"names\":[");
    JSON_EACH(j, json_get(j, r, "names"), t) {
        char *n = names[*nn];
        if (k == NAMES_MAX) { snprintf(err, cap, "%s: at most %d names", title, NAMES_MAX); return -1; }
        if (json_type(j, t) != J_STR || j->t[t].end - j->t[t].start > 60 || !json_str(j, t, n, 64) || !*word_start(n)) { snprintf(err, cap, "%s: a name must be a word or a few, of at most 60 letters", title); return -1; }
        for (int i = 0; i < *nn; i++) { const char *a = after_name(n, names[i]); if (a && !*a) { snprintf(err, cap, "two AIs have the name \"%s\"", n); return -1; } }
        if (k++) puts_(b, ",");
        put_json(b, n); ++*nn;
    }
    puts_(b, "]}");
    return 0;
}

/* An outside service whose tools the AIs may use (direct_mcp.c).  Its token is its own: given, or it stays ("keep": the saved
 * connection that has it), and then only for the address it was given for: whoever is logged in here cannot have the Echo
 * send a token it holds somewhere else */
static int put_connection(struct buf *b, const struct json *j, int o, char *err, size_t cap)
{
    char title[64], url[256], tool[136], key[KEY_MAX], keep_[20], now[256], was[256]; int n = 0;
    if (conf_take(j, o, "title", 0, title, sizeof title) || !title[0]) { snprintf(err, cap, "every connection needs a title of at most 63 letters"); return -1; }
    if (conf_take(j, o, "url", 1, url, sizeof url) || !url[0]) { snprintf(err, cap, "%s: which address?", title); return -1; }
    puts_(b, "{\"title\":"); put_json(b, title); puts_(b, json_bool(j, json_get(j, o, "on"), 1) ? ",\"on\":true" : ",\"on\":false");
    if (put_service(b, j, o, title, NULL, err, cap)) return -1;
    conf_take(j, o, "key", 1, key, sizeof key);
    if (!key[0] && !conf_take(j, o, "keep", 1, keep_, sizeof keep_) && !strncmp(keep_, "connection-", 11)) {
        int e = conf_entry(keep_);
        if (e >= 0) conf_str(e, "key", "", key, sizeof key);
        if (key[0] && strcmp(service_url(j, o, now, sizeof now), service_url(&conf, e, was, sizeof was))) {
            crypto_wipe(key, sizeof key); snprintf(err, cap, "%s: a new address takes its token again", title); return -1; }
    }
    if (key[0]) put_pair(b, "key", key);
    crypto_wipe(key, sizeof key);
    puts_(b, ",\"off\":[");
    JSON_EACH(j, json_get(j, o, "off"), t) {
        if (n == MCP_OFF_MAX) { snprintf(err, cap, "%s: at most %d tools can be switched off", title, MCP_OFF_MAX); return -1; }
        if (json_type(j, t) != J_STR || j->t[t].end - j->t[t].start > 128 || !json_str(j, t, tool, sizeof tool)) { snprintf(err, cap, "%s: that is not a tool", title); return -1; }
        if (n++) puts_(b, ",");
        put_json(b, tool);
    }
    puts_(b, "]}");
    return 0;
}

/* J's connections into B; where it has none ("connections" missing: the other settings were changed) the saved ones stay */
static int put_connections(struct buf *b, const struct json *j, char *err, size_t cap)
{
    int new = json_get(j, 0, "connections"), old = json_get(&conf, 0, "connections"), n = 0;
    if (new < 0) { if (old >= 0) { puts_(b, ",\"connections\":"); wire_raw(b, &conf, old); } return 0; }
    puts_(b, ",\"connections\":[");
    JSON_EACH(j, new, o) {
        if (n == MCP_CONNS) { snprintf(err, cap, "at most %d connections", MCP_CONNS); return -1; }
        if (n++) puts_(b, ",");
        if (put_connection(b, j, o, err, cap)) return -1;
    }
    puts_(b, "]");
    return 0;
}

#define ZONE_SET "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/_+-"
static int colour_ok(const char *c) { return !c[0] || (c[0] == '#' && strlen(c) == 7 && strspn(c + 1, "0123456789abcdefABCDEF") == 6); }
static void try_changed(use_id *old, int nold);
static int save(const char *text, int theirs, char *err, size_t cap)       /* THEIRS: another Echo's, not begun from what is saved here */
{
    struct json j = { 0 }; struct buf b = { 0 }, own = { 0 }; struct use u[USES]; use_id old[USES]; int nold; char p[300], sys[4096], v[64], rev[20], had[20]; int n = 0, nn = 0, wakes = 0, rc = -1; static char names[ROUTES_MAX * NAMES_MAX + 1][64];
    err[0] = 0;
    if (json_parse(&j, text, strlen(text)) || json_type(&j, 0) != J_OBJ) { json_free(&j); snprintf(err, cap, "not understood"); return -1; }
    state_path(p, sizeof p, "direct.json"); const int first = access(p, F_OK) != 0;
    if (first || conf_load()) conf_free();       /* (it has the keys that stay) */
    /* A save says all of it, so it must have begun with what is saved now: else it would undo what another page changed */
    if (!theirs && strcmp(conf_str(0, "rev", "", had, sizeof had), field_str(&j, 0, "rev", "", rev, sizeof rev))) {
        snprintf(err, cap, "these settings were changed on another page meanwhile, so nothing was saved"); rc = -2; goto out; }
    if (fresh_id(rev)) { snprintf(err, cap, "could not be saved: no random numbers"); goto out; }
    nold = conf_uses(&conf, u);
    for (int i = 0; i < nold; i++) use_id_of(u[i], old[i]);
    static const char *const who[] = { "Listening", "Speaking" }, *const extra[] = { "language", "voice" };
    puts_(&b, "{\"version\":1"); put_pair(&b, "rev", rev);
    if (json_get(&j, 0, "connections") >= 0 && json_get(&j, 0, "routes") < 0) {        /* these alone: all else stays as it is saved */
        for (int k = json_first(&conf, 0), o; k >= 0; k = json_next(&conf, 0, o)) {
            o = json_next(&conf, 0, k);
            if (!json_streq(&conf, k, "version") && !json_streq(&conf, k, "rev") && !json_streq(&conf, k, "connections")) { puts_(&b, ","); wire_raw(&b, &conf, k); puts_(&b, ":"); wire_raw(&b, &conf, o); }
        }
        n = json_len(&conf, json_get(&conf, 0, "routes"));
        if (put_connections(&b, &j, err, cap)) goto out;
        goto write;
    }
    for (int i = 0; i < 2; i++) {
        int o = json_get(&j, 0, part_names[i]);
        if (conf_take(&j, o, extra[i], 1, v, sizeof v)) { snprintf(err, cap, "%s: that is not a %s", who[i], extra[i]); goto out; }
        puts_(&b, ",\""); puts_(&b, part_names[i]); puts_(&b, "\":{\"api\":\"openai\"");
        if (v[0]) put_pair(&b, extra[i], v);
        if (put_service(&b, &j, o, who[i], &own, err, cap)) goto out;
        if ((o = json_get(&j, o, "backup")) >= 0) {
            if (conf_take(&j, o, extra[i], 1, v, sizeof v)) { snprintf(err, cap, "%s: that is not a %s", who[i], extra[i]); goto out; }
            puts_(&b, ",\"backup\":{\"api\":\"openai\"");
            if (v[0]) put_pair(&b, extra[i], v);
            if (put_service(&b, &j, o, who[i], &own, err, cap)) goto out;
            puts_(&b, "}");
        }
        puts_(&b, "}");
    }
    if (conf_take(&j, 0, "zone", 1, v, sizeof v) || strspn(v, ZONE_SET) != strlen(v)) { snprintf(err, cap, "that is not a time zone"); goto out; }
    if (v[0]) put_pair(&b, "zone", v);
    if (conf_take(&j, 0, "place", 0, sys, 100)) { snprintf(err, cap, "the town is too long"); goto out; }
    if (sys[0]) put_pair(&b, "place", sys);
    int ring = json_get(&j, 0, "ring");
    if (json_type(&j, ring) == J_OBJ) {
        char h[16], c[16];
        if (conf_take(&j, ring, "home", 1, h, sizeof h) || conf_take(&j, ring, "cloud", 1, c, sizeof c) || !colour_ok(h) || !colour_ok(c)) { snprintf(err, cap, "a colour is written like #00ff40"); goto out; }
        puts_(&b, ",\"ring\":{\"v\":1"); if (h[0]) put_pair(&b, "home", h);
        if (c[0]) put_pair(&b, "cloud", c);
        puts_(&b, "}");
    }
    int pt = json_get(&j, 0, "prompt");
    if (pt >= 0 && json_str(&j, pt, sys, sizeof sys)) {
        if (strlen(sys) >= sizeof sys - 4) { snprintf(err, cap, "the instructions are too long"); goto out; }
        if (sys[0]) put_pair(&b, "prompt", sys);
    }
    puts_(&b, ",\"routes\":[");
    JSON_EACH(&j, json_get(&j, 0, "routes"), r) {
        if (n == ROUTES_MAX) { snprintf(err, cap, "at most %d AIs", ROUTES_MAX); goto out; }
        if (n++) puts_(&b, ",");
        if (put_route(&b, &j, r, &own, names, &nn, &wakes, err, cap)) goto out;
    }
    puts_(&b, "]");
    put_keys(&b, &j, &own);
    if (put_connections(&b, &j, err, cap)) goto out;
write:
    puts_(&b, "}\n");
    if (b.bad) { snprintf(err, cap, "out of memory"); goto out; }
    if (statefile_write(p, 0600, b.p, b.n)) { snprintf(err, cap, "could not be saved: %s", strerror(errno)); goto out; }
    fprintf(stderr, "direct: settings saved, %d AI%s\n", n, n == 1 ? "" : "s");
    if (first) { pthread_mutex_lock(&core_lock); settings_first_direct(); pthread_mutex_unlock(&core_lock); }
    pthread_mutex_lock(&note_lock); health_note.what = T_NONE; voice_gone[0] = 0; pthread_mutex_unlock(&note_lock);      /* it may be what was just put right */
    if (!conf_load()) { try_changed(old, nold); zone_tell(); own_set(); if (direct_running()) { mcp_fresh(&conf); models_look(1); wake_apply(); } }
    rc = 0;
out:
    conf_free();
    json_free(&j);
    if (b.p) crypto_wipe(b.p, b.n);
    if (own.p) crypto_wipe(own.p, own.n);
    buf_free(&b); buf_free(&own);
    return rc;
}
static int save_alone(const char *text, int theirs, char *err, size_t cap) { pthread_mutex_lock(&save_lock); int rc = save(text, theirs, err, cap); pthread_mutex_unlock(&save_lock); return rc; }
int direct_save(const char *text, char *err, size_t cap) { return save_alone(text, 0, err, cap); }
int direct_take(const char *text, char *err, size_t cap) { return save_alone(text, 1, err, cap); }

/* The connection of a program that made itself one (direct_serve.c): the saved one of TITLE gets this address, and a KEY takes the
 * place of its key; where there is none it is added, which takes a KEY.  No address: it goes.  All else stays as it is saved, and
 * where it has the address already nothing is written: its tools are read anew */
int direct_connection(const char *title, const char *url, const char *key, char *err, size_t cap)
{
    struct buf b = { 0 }; int n = 0, found = 0, there = -1, rc = -1;
    pthread_mutex_lock(&save_lock);
    if (conf_load()) conf_free();
    puts_(&b, "{\"connections\":[");
    JSON_EACH(&conf, json_get(&conf, 0, "connections"), o) {
        int same = json_streq(&conf, json_get(&conf, o, "title"), title);
        if (same && (!url || found++)) continue;
        if (same && !key && json_streq(&conf, json_get(&conf, o, "url"), url)) there = n;
        if (n++) puts_(&b, ",");
        if (!same) { wire_raw(&b, &conf, o); continue; }
        puts_(&b, "{\"url\":"); put_json(&b, url); if (key) put_pair(&b, "key", key);
        for (int k = json_first(&conf, o), v; k >= 0; k = json_next(&conf, o, v)) {
            v = json_next(&conf, o, k);
            if (!json_streq(&conf, k, "url") && !(key && json_streq(&conf, k, "key"))) { puts_(&b, ","); wire_raw(&b, &conf, k); puts_(&b, ":"); wire_raw(&b, &conf, v); }
        }
        puts_(&b, "}");
    }
    if (url && !found && key) { puts_(&b, n ? ",{\"title\":" : "{\"title\":"); put_json(&b, title); put_pair(&b, "url", url); put_pair(&b, "key", key); puts_(&b, "}"); }
    puts_(&b, "]}");
    if (url && !found && !key) snprintf(err, cap, "its connection is gone: connect again with a code from the settings page");
    else if (b.bad) snprintf(err, cap, "out of memory");
    else if (there >= 0) { rc = 0; mcp_try(&conf, there); }
    else rc = save(b.p, 1, err, cap);
    conf_free();
    pthread_mutex_unlock(&save_lock);
    if (b.p) crypto_wipe(b.p, b.n);
    buf_free(&b);
    return rc;
}
char *direct_give(void)
{
    struct buf b = { 0 };
    peers_fresh(1);
    if (conf_load()) puts_(&b, "{\"copied_to\":[],\"not_copied_to\":[]}"); else peers_give(conf_text, &b);
    conf_free();
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

/* ---------------------------------------------------------------- tests of the services */

/* Tests, asked for on the page or after a save: without the speaker, the microphones or the memory of a conversation */

static use_id wanted[USES]; static int nwanted, trying;         /* tests to do, the first one under way; the thread that does them is there */
static int count(void *arg, const void *d, size_t n) { (void)d; *(size_t *)arg += n; return 0; }
/* Before the first switch to this mode nobody may have set the clock, and then no certificate is valid yet */
static void clock_wait(void)
{
    if (clock_synced()) return;
    sntp_enabled(1);
    for (int i = 0; i < 150 && !clock_synced(); i++) usleep(100000);
}

/* Whether O's AI has room for a question.  A server at home often has little, and some then leave out the start and say nothing (Ollama).  So it gets all that a
 * real question brings along, and once more with as much again as a few turns of a conversation: it has to count more tokens then.  Its answer does not
 * matter here, and without its start it may never end.  One that does not count, or does not take the limit of the answer, is believed */
static enum trouble try_room(int o, struct question a)
{
    struct buf longer = { 0 }; enum trouble t; long long first = 0; a.most = 16;
    if (!(t = with_names(THINK, o, ask_think_as, &a)) && (first = a.read)) {
        free(a.answer); a.answer = NULL;
        puts_(&longer, a.q); puts_(&longer, " Leave out what follows, it is only to be long:");
        for (int i = 0; i < 8; i++) { puts_(&longer, " "); puts_(&longer, ask_always); }
        if (!longer.bad) a.q = longer.p;
        t = with_names(THINK, o, ask_think_as, &a);
        if (!t && !longer.bad && a.read < first + (long long)longer.n / 8) {        /* (a token is about 4 bytes) */
            fprintf(stderr, "direct: a question is cut: %lld tokens, and %lld with %zu bytes more\n", first, a.read, longer.n); t = T_ROOM;
        }
    }
    free(a.answer); buf_free(&longer);
    return t == T_REFUSED ? T_NONE : t;
}

/* Whether it answers; one whose room we do not know, with all that a question brings along */
static enum trouble try_ai(int o)
{
    struct buf did = { 0 }; const int unknown = !ai_of(o)->id; enum trouble t = T_NONE;
    struct question a = { .q = "Say hello in one short sentence.", .who = unknown ? FOR_TURN : 0, .did = &did, .try_ = 1 };
    if (unknown && direct_running()) mcp_fresh(&conf);
    if (unknown) t = try_room(o, a);
    if (!t) { fault_said[0] = 0; t = with_names(THINK, o, ask_think_as, &a); }
    free(a.answer); buf_free(&did);
    return t;
}

static enum trouble try_one(struct use u)
{
    enum trouble t = T_ODD; size_t bytes = 0;
    names_forget(part_of(u.as), u.o);
    if (!strcmp(u.as, "listen")) {
        char text[300]; int16_t *pcm = calloc(MIC_RATE, sizeof *pcm);       /* a second of silence: whether it answers, not what it hears */
        if (pcm) t = transcribe(u.o, pcm, MIC_RATE, text, sizeof text);
        free(pcm);
    } else if (!strcmp(u.as, "speak")) {
        t = ask_voice(u.o, "Hello.", count, &bytes);
        if (!t && bytes < SPEECH_RATE / 10) t = T_ODD;
    } else if (!strcmp(u.as, "live")) {
        if (direct_running()) mcp_fresh(&conf);         /* with all that a conversation is given */
        t = with_names(LIVE, u.o, live_as, &(struct opening){ .try_ = 1 });
    } else t = try_ai(u.o);
    return t;
}

/* the first of WANTED, by the settings as they are now: it may be in them no longer */
static void try_next(void)
{
    struct timespec a, b; struct use u[USES]; use_id want, id; char who[80]; int n = conf_load() ? 0 : conf_uses(&conf, u), i = 0;
    pthread_mutex_lock(&tried_lock); memcpy(want, wanted[0], sizeof want); pthread_mutex_unlock(&tried_lock);
    while (i < n && (use_id_of(u[i], id), memcmp(id, want, sizeof id))) i++;
    if (i < n) {
        fault_said[0] = 0;
        clock_gettime(CLOCK_MONOTONIC, &a); enum trouble t = try_one(u[i]); clock_gettime(CLOCK_MONOTONIC, &b);
        did_go(u[i], t, (long)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000));
        if (!t) {                           /* the last trouble was its own: over */
            if (!strcmp(u[i].as, "listen") || !strcmp(u[i].as, "speak")) snprintf(who, sizeof who, "%s", u[i].as[0] == 'l' ? "Listening" : "Speaking");
            else conf_str(u[i].o, "title", "that AI", who, sizeof who);
            pthread_mutex_lock(&note_lock); if (!strcmp(health_note.who, who)) health_note.what = T_NONE; pthread_mutex_unlock(&note_lock);
        }
    }
    conf_free();
}

static void *try_thread(void *arg)
{
    static const int never = 0; (void)arg;
    stopper = &never;
    clock_wait();
    pthread_mutex_lock(&tried_lock);
    while (nwanted) {
        pthread_mutex_unlock(&tried_lock);
        try_next();
        pthread_mutex_lock(&tried_lock);
        memmove(wanted, wanted + 1, sizeof *wanted * (size_t)--nwanted);
    }
    trying = 0;
    pthread_mutex_unlock(&tried_lock);
    return NULL;
}

static int want(const use_id id)
{
    pthread_t t; int rc = 0;
    pthread_mutex_lock(&tried_lock);
    if (id_in(wanted, nwanted, id) < 0) {
        if (nwanted == USES) rc = -1; else memcpy(wanted[nwanted++], id, sizeof(use_id));
        if (!trying) { if (pthread_create(&t, NULL, try_thread, NULL)) { nwanted = 0; rc = -1; } else { pthread_detach(t); trying = 1; } }
    }
    pthread_mutex_unlock(&tried_lock);
    return rc;
}

/* After a save: what it changed is tried once, where there is a key or an address to try and no word yet that it works.  OLD:
 * what the settings had before */
static void try_changed(use_id *old, int nold)
{
    struct use u[USES]; int n = conf_uses(&conf, u); char v[KEY_MAX]; use_id id;
    for (int i = 0; i < n; i++) {
        use_id_of(u[i], id);
        if (id_in(old, nold, id) >= 0 || (!conf_str(u[i].o, "url", "", v, sizeof v)[0] && !service_key(u[i].o, v, sizeof v)[0]) || (!strcmp(u[i].as, "live") && live_of(u[i].o) < 0)) continue;
        pthread_mutex_lock(&tried_lock); int k = tried_at(id), works = k >= 0 && !tried[k].what; pthread_mutex_unlock(&tried_lock);
        if (!works) want(id);
    }
    crypto_wipe(v, sizeof v);
}

int direct_try(const char *what)
{
    use_id id; int rc = conf_load(), link = !strncmp(what, "connection-", 11), e = rc || link ? -1 : conf_entry(what);
    if (link) rc = rc ? -1 : mcp_try(&conf, atoi(what + 11));
    else if (e < 0) rc = -1;
    else { use_id_of((struct use){ !strncmp(what, "live-", 5) ? "live" : !strncmp(what, "listen", 6) ? "listen" : !strncmp(what, "speak", 5) ? "speak" : "ai", e }, id); rc = want(id); }
    conf_free();
    return rc;
}

int direct_speech(const char *where)
{
    char p[300], w[16];
    if (strcmp(where, "home") && strcmp(where, "cloud") && strcmp(where, "saved")) return -1;
    state_path(p, sizeof p, "speech"); snprintf(w, sizeof w, "%s\n", where);
    return statefile_write(p, 0644, w, strlen(w)) ? -1 : 0;
}

/* ---------------------------------------------------------------- the status */

/* "tried": how U did last, null while nobody knows */
static void status_tried(struct buf *b, const char *key, struct use u)
{
    use_id id; char v[60]; use_id_of(u, id);
    puts_(b, ",\""); puts_(b, key); puts_(b, "\":");
    pthread_mutex_lock(&tried_lock);
    int i = tried_at(id);
    if (id_in(wanted, nwanted, id) >= 0) puts_(b, "{\"what\":\"trying\"}");
    else if (i < 0) puts_(b, "null");
    else { snprintf(v, sizeof v, "{\"ms\":%ld", tried[i].ms); puts_(b, v); put_pair(b, "what", troubles[tried[i].what].id); put_pair(b, "said", tried[i].said); puts_(b, "}"); }
    pthread_mutex_unlock(&tried_lock);
}

/* KEY: what U's service is asked for now, which may be something else than what is set */
static void status_now(struct buf *b, const char *key, struct use u)
{
    int part = part_of(u.as); struct names n = names_now(part, u.o); char url[256], ends[11];
    model_ends(service_url(&conf, u.o, url, sizeof url), n.model, ends);
    puts_(b, ",\""); puts_(b, key); puts_(b, "\":{\"model\":"); put_json(b, n.model);
    if (part != HEAR && part != THINK) put_pair(b, "voice", n.voice);
    if (ends[0]) put_pair(b, "ends", ends);
    puts_(b, "}");
}

static void status_service(struct buf *b, struct use u)
{
    int o = u.o;
    static const char *const f[] = { "title", "api", "url", "model", "effort", "language", "voice" }; char v[KEY_MAX], url[256];
    puts_(b, "{\"has_key\":"); puts_(b, service_key(o, v, sizeof v)[0] ? "true" : "false");
    crypto_wipe(v, sizeof v);
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) if (conf_str(o, f[i], "", v, sizeof v)[0]) put_pair(b, f[i], v);
    put_pair(b, "goes_to", service_url(&conf, o, url, sizeof url));
    if (own_label(o, v, sizeof v)[0]) put_pair(b, "own", v);
    status_now(b, "now", u);
    status_tried(b, "tried", u);
}

static void put_update(struct buf *b)
{
    struct update_state u; update_get(&u);
    putf(b, "{\"newer\":%s,\"busy\":%s,\"percent\":%d,\"looked\":%s", update_newer(&u) ? "true" : "false", u.in_progress ? "true" : "false", (int)u.progress, u.url[0] ? "true" : "false");
    put_pair(b, "channel", update_channels[update_channel(-1)]); put_pair(b, "latest", u.latest); put_pair(b, "url", u.url); put_pair(b, "failed", u.failed ? u.summary : ""); put_pair(b, "source", update_source()); puts_(b, "}");
}

char *direct_status(void)
{
    struct buf b = { 0 }; char p[300], v[4096]; int n = 0;
    state_path(p, sizeof p, "direct.json");
    if (access(p, F_OK) || conf_load()) conf_free();
    if (direct_running()) models_look(0);
    puts_(&b, "{\"direct\":"); puts_(&b, direct_running() ? "true" : "false");
    put_pair(&b, "usual_prompt", ask_prompt);
    int any = conf.t != NULL;
    put_pair(&b, "rev", any ? conf_str(0, "rev", "", v, sizeof v) : "");
    put_pair(&b, "prompt", any ? conf_str(0, "prompt", "", v, sizeof v) : "");
    put_pair(&b, "zone", any ? conf_str(0, "zone", "", v, sizeof v) : ""); put_pair(&b, "place", any ? conf_str(0, "place", "", v, sizeof v) : "");
    int ring = any ? json_get(&conf, 0, "ring") : -1;
    puts_(&b, ",\"ring\":"); if (ring < 0) puts_(&b, "null"); else { puts_(&b, "{\"v\":1"); put_pair(&b, "home", conf_str(ring, "home", "", v, sizeof v)); put_pair(&b, "cloud", conf_str(ring, "cloud", "", v, sizeof v)); puts_(&b, "}"); }
    pthread_mutex_lock(&core_lock); int stuck = own_now.tries > 0; pthread_mutex_unlock(&core_lock);
    puts_(&b, ",\"own\":"); own_put(&b, stuck);
    puts_(&b, ",\"serves\":"); puts_(&b, serve_on() ? "true" : "false"); puts_(&b, ",\"programs\":"); serve_programs(&b); putf(&b, ",\"joined\":%d", serve_joined());
    put_pair(&b, "wish", speech_wish() == 1 ? "home" : speech_wish() == 0 ? "cloud" : "");
    for (int i = 0; i < 2; i++) {
        int o = any ? json_get(&conf, 0, part_names[i]) : -1, k = any ? json_get(&conf, o, "backup") : -1;
        puts_(&b, i ? ",\"speak\":" : ",\"listen\":"); status_service(&b, (struct use){ part_names[i], o }); puts_(&b, at_home(o) ? ",\"home\":true" : ",\"home\":false");
        if (k >= 0) { puts_(&b, ",\"backup\":"); status_service(&b, (struct use){ part_names[i], k }); puts_(&b, at_home(k) ? ",\"home\":true}" : ",\"home\":false}"); }
        puts_(&b, "}");
    }
    puts_(&b, ",\"services\":"); catalog_put(&b);
    /* where the next request's speech goes, a service that is down now left out: as service_of() will choose */
    for (int i = 0; i < 2; i++) { int x; put_pair(&b, i ? "speaks" : "hears", any ? at_home(service_of(i, &x)) ? "home" : "cloud" : ""); }
    puts_(&b, ",\"notes\":"); notes_put(&b); puts_(&b, notes_learning(-1) ? ",\"learns\":true,\"past\":" : ",\"learns\":false,\"past\":"); past_put(&b); puts_(&b, ",\"lists\":"); lists_put(&b); puts_(&b, ",\"calendars\":"); calendars_put(&b); puts_(&b, ",\"certs\":"); certs_put(&b); peers_fresh(1); puts_(&b, ",\"echos\":["); peers_names(&b); puts_(&b, "],\"update\":"); put_update(&b); puts_(&b, ",\"usage\":"); usage_put(&b); puts_(&b, ",\"month\":"); usage_counts(&b, 1); puts_(&b, ",\"timers\":"); plans_items(&b); status_wake(&b);
    puts_(&b, ",\"routes\":[");
    if (any) JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) {
        int k = 0;
        if (n++) puts_(&b, ",");
        status_service(&b, (struct use){ "ai", r });
        if (json_get(&conf, r, "live") >= 0) { puts_(&b, ",\"live\":"); wire_raw(&b, &conf, json_get(&conf, r, "live")); status_now(&b, "live_now", (struct use){ "live", r }); status_tried(&b, "live_tried", (struct use){ "live", r }); }
        if (json_get(&conf, r, "voices") >= 0) { puts_(&b, ",\"voices\":"); wire_raw(&b, &conf, json_get(&conf, r, "voices")); }
        puts_(&b, ",\"names\":[");
        JSON_EACH(&conf, json_get(&conf, r, "names"), t) if (json_str(&conf, t, v, 64)) { if (k++) puts_(&b, ","); put_json(&b, v); }
        puts_(&b, "]}");
    }
    puts_(&b, "]");
    puts_(&b, ",\"connections\":"); mcp_status(&conf, &b);
    puts_(&b, ",\"trouble\":");
    pthread_mutex_lock(&note_lock);
    if (health_note.what == T_NONE) puts_(&b, "null");
    else {
        snprintf(v, sizeof v, "{\"ago_s\":%ld", (long)(mono() - health_note.at)); puts_(&b, v);
        put_pair(&b, "what", troubles[health_note.what].id); put_pair(&b, "who", health_note.who); put_pair(&b, "said", health_note.said); puts_(&b, "}");
    }
    put_pair(&b, "voice_gone", voice_gone);
    pthread_mutex_unlock(&note_lock);
    puts_(&b, "}");
    conf_free();
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

char *direct_models(void)
{
    struct buf b = { 0 }; struct use u[USES]; char at[256], was[256]; int n = conf_load() ? 0 : conf_uses(&conf, u), k = 0;
    if (n) models_look(0);
    puts_(&b, "{");
    for (int i = 0, old; i < n; i++) {
        service_url(&conf, u[i].o, at, sizeof at);
        for (old = 0; old < i && strcmp(service_url(&conf, u[old].o, was, sizeof was), at); ) old++;
        if (old < i) continue;
        if (k++) puts_(&b, ",");
        put_json(&b, at); puts_(&b, ":"); models_put(&b, at);
    }
    puts_(&b, "}");
    conf_free();
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

/* ---------------------------------------------------------------- a request by its words */

#define REFUSE(d, ...) snprintf((d)->err, sizeof (d)->err, __VA_ARGS__)
#define BAD "bad request"

/* Each gets the whole request ASK, or for a sealed one what was in it, and leaves D as it is when it is done and there is nothing to tell */
static void save_sent(const char *ask, struct direct_done *d) { if (direct_save(ask, d->err, sizeof d->err) == -2) d->code = 409; }
static void test(const char *ask, struct direct_done *d)
{
    char what[20]; int i;
    if (sscanf(ask, "test %19s", what) != 1) REFUSE(d, BAD);
    else if (sscanf(what, "calendar-%d", &i) == 1 ? calendar_try(i) : direct_try(what)) REFUSE(d, "there is nothing like that to test, or it is being tested");
}
static void speech(const char *ask, struct direct_done *d) { char what[20]; if (sscanf(ask, "speech %19s", what) != 1 || direct_speech(what)) REFUSE(d, BAD); }
static void plan(const char *ask, struct direct_done *d) { plans_page(ask + 5, d->err, sizeof d->err); }
static void cancel(const char *ask, struct direct_done *d)
{
    const char *n = ask + 7;
    if (!isdigit((unsigned char)*n) || strspn(n, "0123456789") != strlen(n) || strlen(n) >= 10) REFUSE(d, BAD);
    else if (!plans_cancel(atoi(n))) REFUSE(d, "it is over already");
}
static void ring(const char *ask, struct direct_done *d)
{
    time_t then;
    if (!plans_ring(ask[6] == 'n' ? PLANS_SNOOZE_MIN : 0, &then)) REFUSE(d, "it is over already");
}
static void remember(const char *ask, struct direct_done *d)
{
    int number; const char *why = notes_add(ask + 9, &number);
    if (why) REFUSE(d, "%s", why);
}
static void forget(const char *ask, struct direct_done *d)
{
    char what[20];
    if (sscanf(ask, "forget %9[0-9]", what) != 1) { REFUSE(d, BAD); return; }
    if (!atoi(what)) direct_unlearn();
    if (!notes_forget(atoi(what))) REFUSE(d, "it is forgotten already");
}
static void list(const char *ask, struct direct_done *d) { lists_page(ask + 5, d->err, sizeof d->err); }
static void learn(const char *ask, struct direct_done *d)
{
    int on = ask[7] == 'n'; if (notes_learning(on) != on) REFUSE(d, "it could not be saved"); if (!on) direct_unlearn();
}
static void past(const char *ask, struct direct_done *d) { if (ask[5] == 'f' ? past_forget() : past_switch(ask[6] == 'n')) REFUSE(d, "it could not be saved"); }
static void calendar(const char *ask, struct direct_done *d) { calendar_add(ask, d->err, sizeof d->err); }
static void uncalendar(const char *ask, struct direct_done *d) { if (calendar_remove(ask + 16)) REFUSE(d, "it is gone already"); }
static void trust(const char *ask, struct direct_done *d) { certs_page(ask, d->err, sizeof d->err); }
static void update(const char *ask, struct direct_done *d)
{
    if (!direct_running() || update_channel(-1) == UPDATE_OFF) REFUSE(d, "online updates are off");
    else if (ask[7] == 'l') update_check();
    else { fprintf(stderr, "web: the newest version is to be installed\n"); update_install(); }
}
static void copy(const char *ask, struct direct_done *d) { (void)ask; if (!(d->json = direct_give())) { d->code = 503; REFUSE(d, "no memory"); } }
static void disconnect(const char *ask, struct direct_done *d) { (void)ask; if (a2dp_leave_now() < 0) REFUSE(d, "Bluetooth audio is not available"); }
static void pairing(const char *ask, struct direct_done *d)
{
    (void)ask;
    if (!direct_running() || !core_sendspin_port) { d->code = 404; REFUSE(d, "not found"); return; }
    sendspin_pairing_token(d->secret, sizeof d->secret); d->name = "pairing";
    fprintf(stderr, "web: the pairing token was shown on the settings page\n");
}
static void serve(const char *ask, struct direct_done *d)
{
    int on = ask[7] == 'n';
    if (serve_switch(on, d->secret)) { REFUSE(d, "the Echo could not save it"); return; }
    fprintf(stderr, "web: other programs may use this Echo: %s\n", on ? "yes, with a new token" : "no");
    if (on) d->name = "token";
}
static void serve_program(const char *ask, struct direct_done *d)
{
    if (!strcmp(ask, "serve code")) { if (serve_code(d->secret)) REFUSE(d, "the Echo could not save it"); else d->name = "code"; }
    else if (serve_forget(ask + 13)) REFUSE(d, "it is gone already");
    if (!d->err[0]) fprintf(stderr, "web: %s\n", d->name ? "a program may connect itself to this Echo, within ten minutes" : "a program that connected itself was let go");
}
static void wake(const char *ask, struct direct_done *d)
{
    int rc = direct_wake(ask + 5);
    if (rc) REFUSE(d, rc == -2 ? "that word starts a live conversation: choose another one for that first" : "this Echo has no such wake word");
}
static void connect_to(const char *ask, struct direct_done *d)
{
    int rc = direct_connect(ask[8] == 'd');
    if (rc) REFUSE(d, "%s", rc == -2 ? "add an AI first" : "the Echo could not be asked to start again");
}

enum { ALONE, MORE, SEALED };       /* the words are the whole request; more comes after them; and that is sealed */
static const struct kind { const char *words; void (*run)(const char *ask, struct direct_done *d); int then; } kinds[] = {
    { "save ", save_sent, SEALED }, { "test", test, MORE }, { "speech", speech, MORE },
    { "plan ", plan, MORE }, { "cancel ", cancel, MORE }, { "ring stop", ring, ALONE }, { "ring snooze", ring, ALONE },
    { "remember ", remember, MORE }, { "forget", forget, MORE }, { "list ", list, MORE },
    { "learn on", learn, ALONE }, { "learn off", learn, ALONE }, { "past on", past, ALONE }, { "past off", past, ALONE }, { "past forget", past, ALONE },
    { "calendar add ", calendar, SEALED }, { "calendar remove ", uncalendar, MORE }, { "trust ", trust, MORE }, { "untrust ", trust, MORE },
    { "update look", update, ALONE }, { "update install", update, ALONE }, { "copy", copy, ALONE }, { "disconnect", disconnect, ALONE },
    { "pairing", pairing, ALONE }, { "serve on", serve, ALONE }, { "serve off", serve, ALONE }, { "serve code", serve_program, ALONE }, { "serve forget ", serve_program, MORE }, { "wake ", wake, MORE },
    { "connect direct", connect_to, ALONE }, { "connect ha", connect_to, ALONE },
};
static const struct kind *kind_of(const char *ask)
{
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++)
        if (kinds[i].then == ALONE ? !strcmp(ask, kinds[i].words) : !strncmp(ask, kinds[i].words, strlen(kinds[i].words))) return &kinds[i];
    return NULL;
}
size_t direct_sealed(const char *ask) { const struct kind *k = kind_of(ask); return k && k->then == SEALED ? strlen(k->words) : 0; }
void direct_do(const char *ask, const char *opened, struct direct_done *d)
{
    const struct kind *k = kind_of(ask);
    if (k && k->then == SEALED) ask = opened;
    if (k && ask) k->run(ask, d); else REFUSE(d, BAD);
    if (d->err[0] && !d->code) d->code = 400;
}
