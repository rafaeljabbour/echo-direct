/* The save: what the settings page, another Echo or a program that connects itself sends becomes state/direct.json.  All of it is
 * looked at first, so nothing half or wrong is ever written, and a key that was not typed again stays with its address.  Then what
 * changed is tried once (direct_try.c) */
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "ai.h"
#include "clock.h"
#include "core.h"
#include "direct.h"
#include "direct_buf.h"
#include "direct_conf.h"
#include "direct_health.h"
#include "direct_held.h"
#include "direct_mcp.h"
#include "direct_models.h"
#include "direct_peers.h"
#include "direct_run.h"
#include "direct_try.h"
#include "json.h"
#include "live.h"
#include "settings.h"
#include "statefile.h"
#include "../third_party/monocypher.h"

static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;
#define NAMES_MAX 8
#define VOICES_MAX 4                        /* an AI's own ones: speaking has two services */

static int fresh_id(char id[17])            /* a word nothing had before: 0, or -1 */
{
    uint8_t r[8]; FILE *f = fopen("/dev/urandom", "rb"); int ok = f && fread(r, sizeof r, 1, f) == 1;
    if (f) fclose(f);
    if (ok) hex_of(id, r, sizeof r);
    return ok ? 0 : -1;
}

/* What all entries have, from J's OBJ into B: address, model and the plain fields.  A key typed for all that goes to its service is left to
 * put_keys; one of its own ("own": true with a key just typed, else its label) goes into OWN (NULL: there is no such thing
 * here), as "keys" has them.  0, or -1 and why in ERR */
static int put_service(struct buf *b, const struct json *j, int obj, const char *who, struct buf *own, char *err, size_t cap)
{
    char url[256], model[100], v[64], key[KEY_MAX], label[20] = ""; int mine = json_get(j, obj, "own"), typed, rc = -1;
    if (conf_take(j, obj, "url", 1, url, sizeof url) || (url[0] && strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) || strpbrk(url, "@?#")) {
        snprintf(err, cap, "%s: the address must start with https:// or http://", who); return -1; }
    if (!strncmp(url, "http://", 7) && !direct_home_url(url)) {     /* (as a calendar's and the phone's: direct_calendar.c, direct_phone.c) */
        snprintf(err, cap, "%s: an address outside your home network must start with https://, or everybody on the way could read the key and what is said", who); return -1; }
    if (conf_take(j, obj, "model", 1, model, sizeof model)) { snprintf(err, cap, "%s: that is not a model's name", who); return -1; }
    if (conf_take(j, obj, "key", 1, key, KEY_MAX)) { snprintf(err, cap, "%s: that is not a key", who); goto out; }
    if (url[0]) put_pair(b, "url", url);
    if (model[0]) put_pair(b, "model", model);
    for (int i = FIELDS_KNOWN; own && conf_fields[i]; i++) {
        if (conf_take(j, obj, conf_fields[i], 1, v, sizeof v)) { snprintf(err, cap, "%s: unknown %s", who, conf_fields[i]); goto out; }
        if (v[0]) put_pair(b, conf_fields[i], v);
    }
    if (!own || mine < 0) { rc = 0; goto out; }
    service_url(j, obj, url, sizeof url); typed = key[0] != 0;
    if (typed ? fresh_id(label) : conf_take(j, obj, "own", 1, label, sizeof label) || (!own_key(j, label, url, key, sizeof key) && !own_key(&conf, label, url, key, sizeof key))) {
        snprintf(err, cap, "%s: its own key has to be typed again", who); goto out; }
    put_pair(b, "own", label);
    puts_(own, ",{\"url\":"); put_json(own, url); put_pair(own, "own", label); put_pair(own, "key", key); puts_(own, "}"); rc = 0;
out:
    crypto_wipe(key, sizeof key);
    return rc;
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
    if (!live_fits(v[0], api)) { snprintf(err, cap, "%s cannot talk live", who); return -1; }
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
    char title[80], api[16]; int k = 0;
    if (conf_take(j, r, "title", 0, title, sizeof title) || !title[0]) { snprintf(err, cap, "every AI needs a title of at most 79 letters"); return -1; }
    if (conf_take(j, r, "api", 1, api, sizeof api) || strcmp(ai_api(api), api)) { snprintf(err, cap, "%s: unknown kind of service", title); return -1; }
    if (json_get(j, r, "model") < 0 || !j->t[json_get(j, r, "model")].end || json_streq(j, json_get(j, r, "model"), "")) { snprintf(err, cap, "%s: which model?", title); return -1; }
    puts_(b, "{\"title\":"); put_json(b, title);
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
    int held = !conf_take(j, o, "url", 0, url, sizeof url) && !strncmp(url, HELD_URL, strlen(HELD_URL));      /* a program that comes to the Echo (direct_held.c): its name, as it is */
    if ((!held && conf_take(j, o, "url", 1, url, sizeof url)) || !url[0]) { snprintf(err, cap, "%s: which address?", title); return -1; }
    puts_(b, "{\"title\":"); put_json(b, title); puts_(b, json_bool(j, json_get(j, o, "on"), 1) ? ",\"on\":true" : ",\"on\":false");
    if (held) put_pair(b, "url", url);
    else if (put_service(b, j, o, title, NULL, err, cap)) return -1;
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

/* J's connections into B */
static int put_connections(struct buf *b, const struct json *j, char *err, size_t cap)
{
    int new = json_get(j, 0, "connections"), n = 0;
    if (new < 0) return 0;
    puts_(b, ",\"connections\":[");
    JSON_EACH(j, new, o) {
        if (n == MCP_CONNS) { snprintf(err, cap, "at most %d connections", MCP_CONNS); return -1; }
        if (n++) puts_(b, ",");
        if (put_connection(b, j, o, err, cap)) return -1;
    }
    puts_(b, "]");
    return 0;
}

/* A language as a browser names it, "de", "pt-BR", "zh-Hant-TW", made lower case up to its first hyphen: 1.  It goes into a question to an AI and into an address */
static int language_ok(char *l)
{
    size_t n = strlen(l), first = strcspn(l, "-");
    for (size_t i = 0; i < n; i++) if (!isalnum((unsigned char)l[i]) && (l[i] != '-' || !i || l[i - 1] == '-' || !l[i + 1])) return 0;
    for (size_t i = 0; i < first; i++) { if (!isalpha((unsigned char)l[i])) return 0; l[i] = (char)tolower((unsigned char)l[i]); }
    return n < 20 && (first == 2 || first == 3);
}
/* The household's language into LANG: the one sent, else the one saved, which stays.  A home that has none learns the BROWSER's: always at the first save,
 * which is the setup; later only if nobody chose one for listening either and the browser's country is the home's (ZONE's): a German phone in Germany.  So a
 * home that works in English does not turn German because a guest's phone saved something, and one that says nothing changes nothing */
static int household(const struct json *j, int first, const char *zone, char lang[20])
{
    char b[20], cc[3], hears[20]; const char *region; const int sent = json_get(j, 0, "language");
    if (sent < 0) { conf_str(0, "language", "", lang, 20); if (lang[0] && !language_ok(lang)) lang[0] = 0; }
    else if (conf_take(j, 0, "language", 1, lang, 20) || (lang[0] && !language_ok(lang))) return -1;
    if (lang[0] || sent >= 0 || conf_take(j, 0, "browser", 1, b, sizeof b) || !b[0] || !language_ok(b)) return 0;
    conf_take(j, json_get(j, 0, "listen"), "language", 0, hears, sizeof hears);
    if (first || (!hears[0] && (region = strrchr(b, '-')) && strlen(region + 1) == 2 && clock_zone_country(zone, cc) && !strcasecmp(region + 1, cc))) memcpy(lang, b, 20);
    return 0;
}

#define ZONE_SET "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/_+-"
static int colour_ok(const char *c) { return !c[0] || (c[0] == '#' && strlen(c) == 7 && strspn(c + 1, "0123456789abcdefABCDEF") == 6); }
/* What J does not have stays as it is saved, whatever it is, and goes into B.  The speech services and the keys come and stay with the AIs, and the
 * language is household()'s.  PART 0: J is all that there is, but for the connections */
static void put_kept(struct buf *b, const struct json *j, int part)
{
    char k[24];
    for (int m = json_first(&conf, 0), o; m >= 0; m = json_next(&conf, 0, o)) {
        o = json_next(&conf, 0, m); json_str(&conf, m, k, sizeof k);
        const char *with = !strcmp(k, "listen") || !strcmp(k, "speak") || !strcmp(k, "keys") ? "routes" : k;
        if (json_get(j, 0, with) >= 0 || (!part && strcmp(k, "connections")) || !strcmp(k, "version") || !strcmp(k, "rev") || !strcmp(k, "language")) continue;
        puts_(b, ","); wire_raw(b, &conf, m); puts_(b, ":"); wire_raw(b, &conf, o);
    }
}
static int save(const char *text, int theirs, char *err, size_t cap)       /* THEIRS: another Echo's, not begun from what is saved here */
{
    struct json j = { 0 }; struct buf b = { 0 }, own = { 0 }; struct use u[USES]; use_id old[USES]; int nold; char p[300], sys[4096], v[64], rev[20], had[20], lang[20]; int n = 0, nn = 0, wakes = 0, rc = -1; static char names[ROUTES_MAX * NAMES_MAX + 1][64];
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
    static const char *const who[] = { "Listening", "Speaking" };
    /* An older page leaves out what it clears, and so does another Echo: only who says "partial" means that the rest stays.  Connections alone are that anyway */
    const int routes = json_get(&j, 0, "routes"), part = json_bool(&j, json_get(&j, 0, "partial"), 0) || (json_get(&j, 0, "connections") >= 0 && routes < 0);
    if (part && ((json_get(&j, 0, "listen") >= 0) != (routes >= 0) || (json_get(&j, 0, "speak") >= 0) != (routes >= 0))) { snprintf(err, cap, "routes, listen and speak come together: their keys are kept as one"); goto out; }
    puts_(&b, "{\"version\":1"); put_pair(&b, "rev", rev); put_kept(&b, &j, part);
    if (conf_take(&j, 0, "zone", 1, v, sizeof v) || strspn(v, ZONE_SET) != strlen(v)) { snprintf(err, cap, "that is not a time zone"); goto out; }
    if (v[0]) put_pair(&b, "zone", v);
    if (household(&j, first, v, lang)) { snprintf(err, cap, "that is not a language: two letters, such as de or pt-BR"); goto out; }
    if (lang[0]) put_pair(&b, "language", lang);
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
    if (part && routes < 0) n = json_len(&conf, json_get(&conf, 0, "routes"));
    else {
        for (int i = 0; i < 2; i++) {
            const int o = json_get(&j, 0, part_names[i]), second = json_get(&j, o, "backup");
            puts_(&b, i ? ",\"speak\":{\"v\":1" : ",\"listen\":{\"v\":1");
            if (put_service(&b, &j, o, who[i], &own, err, cap)) goto out;
            if (second >= 0) { puts_(&b, ",\"backup\":{\"v\":1"); if (put_service(&b, &j, second, who[i], &own, err, cap)) goto out; puts_(&b, "}"); }
            puts_(&b, "}");
        }
        puts_(&b, ",\"routes\":[");
        JSON_EACH(&j, routes, r) {
            if (n == ROUTES_MAX) { snprintf(err, cap, "at most %d AIs", ROUTES_MAX); goto out; }
            if (n++) puts_(&b, ",");
            if (put_route(&b, &j, r, &own, names, &nn, &wakes, err, cap)) goto out;
        }
        puts_(&b, "]");
        put_keys(&b, &j, &own);
    }
    if (put_connections(&b, &j, err, cap)) goto out;
    puts_(&b, "}\n");
    if (b.bad) { snprintf(err, cap, "out of memory"); goto out; }
    if (statefile_write(p, 0600, b.p, b.n)) { snprintf(err, cap, "could not be saved: %s", strerror(errno)); goto out; }
    fprintf(stderr, "direct: settings saved, %d AI%s\n", n, n == 1 ? "" : "s");
    if (first) { pthread_mutex_lock(&core_lock); settings_first_direct(); pthread_mutex_unlock(&core_lock); }
    pthread_mutex_lock(&note_lock); health_note.what = T_NONE; memset(voice_gone, 0, sizeof voice_gone); pthread_mutex_unlock(&note_lock);      /* it may be what was just put right */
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

/* The connection of a program that made itself one (direct_serve.c): the saved one of TITLE gets this address, and has no key; where there is
 * none it is added, if ADD.  One that is no program is left alone, with its key.  No address: it goes.  All else stays as it is saved, and where it has the address already nothing is written: its
 * tools are read anew */
int direct_connection(const char *title, const char *url, int add, char *err, size_t cap)
{
    struct buf b = { 0 }; int n = 0, found = 0, there = -1, other = 0, rc = -1; char was[256];
    pthread_mutex_lock(&save_lock);
    if (conf_load()) conf_free();
    puts_(&b, "{\"connections\":[");
    JSON_EACH(&conf, json_get(&conf, 0, "connections"), o) {
        int same = json_streq(&conf, json_get(&conf, o, "title"), title);
        if (same && strncmp(json_str(&conf, json_get(&conf, o, "url"), was, sizeof was) ? was : "", HELD_URL, strlen(HELD_URL))) other = 1;
        if (same && (!url || found++)) continue;
        if (same && json_streq(&conf, json_get(&conf, o, "url"), url)) there = n;
        if (n++) puts_(&b, ",");
        if (!same) { wire_raw(&b, &conf, o); continue; }
        puts_(&b, "{\"url\":"); put_json(&b, url);
        for (int k = json_first(&conf, o), v; k >= 0; k = json_next(&conf, o, v)) {
            v = json_next(&conf, o, k);
            if (!json_streq(&conf, k, "url") && !json_streq(&conf, k, "key")) { puts_(&b, ","); wire_raw(&b, &conf, k); puts_(&b, ":"); wire_raw(&b, &conf, v); }
        }
        puts_(&b, "}");
    }
    if (url && !found && add) { puts_(&b, n ? ",{\"title\":" : "{\"title\":"); put_json(&b, title); put_pair(&b, "url", url); puts_(&b, "}"); }
    puts_(&b, "]}");
    if (other) snprintf(err, cap, "the Echo has a connection of that name already, which is no program: rename one of the two");
    else if (url && !found && !add) snprintf(err, cap, "its connection is gone: connect again with a code from the settings page");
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
