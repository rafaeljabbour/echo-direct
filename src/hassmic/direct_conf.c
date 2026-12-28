#include "direct_conf.h"
#include <ctype.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "direct.h"
#include "direct_buf.h"
#include "direct_catalog.h"
#include "direct_wire.h"
#include "../third_party/monocypher.h"

/* As read last by this thread: the worker's, or a request's to the settings page or its test, which free it (conf_free) */
__thread struct json conf; __thread char *conf_text;

static atomic_int running;                  /* this start is in direct mode */
int  direct_running(void) { return atomic_load(&running); }
void direct_runs(void) { atomic_store(&running, 1); }

void conf_free(void) { json_free(&conf); memset(&conf, 0, sizeof conf); free(conf_text); conf_text = NULL; }
int conf_load(void)
{
    size_t n;
    conf_free();
    if (!(conf_text = state_read("direct.json", &n))) { fprintf(stderr, "direct: no direct.json: %s\n", strerror(errno)); return -1; }
    if (!json_parse(&conf, conf_text, n) && json_type(&conf, 0) == J_OBJ) return 0;
    conf_free();
    fprintf(stderr, "direct: direct.json is not valid JSON\n");
    return -1;
}
/* For what the tools ask for, on whatever thread: the worker has the settings already, a live conversation and a program's request do not.  1: loaded now, conf_free() after it */
int conf_need(void) { return !conf.t && !conf_load(); }
const char *conf_str(int obj, const char *key, const char *def, char *out, size_t cap) { return field_str(&conf, obj, key, def, out, cap); }
void direct_place(char *out, size_t cap)
{
    char p[300]; state_path(p, sizeof p, "direct.json"); out[0] = 0;
    if (!access(p, F_OK) && !conf_load()) conf_str(0, "place", "", out, cap);
    conf_free();
}

/* where OBJ's requests go, without the slash at its end */
const char *service_url(const struct json *j, int obj, char *out, size_t cap)
{
    char api[24], usual[256]; field_str(j, obj, "api", "openai", api, sizeof api);
    field_str(j, obj, "url", catalog_url(ai_api(api), usual, sizeof usual), out, cap);
    for (size_t l = strlen(out); l && out[l - 1] == '/'; ) out[--l] = 0;
    return out;
}
int at_home(int o) { char u[256]; service_url(&conf, o, u, sizeof u); return direct_home_url(u); }
int is_proven(int o) { char u[256]; return !strncmp(service_url(&conf, o, u, sizeof u), "https://", 8); }

const char *const conf_fields[] = { "title", "url", "model", "voice", "api", "effort", "language", NULL };
const char *const part_names[] = { "listen", "speak", "ai", "live" };
static const char *const jobs[] = { "listen", "speak", "think", "live" };       /* as catalog.json calls them */
int part_of(const char *as) { int i = 0; while (strcmp(as, part_names[i])) i++; return i; }
int conf_uses(const struct json *j, struct use *u)
{
    int n = 0;
    JSON_EACH(j, json_get(j, 0, "routes"), r) if (n < 2 * ROUTES_MAX) {
        u[n++] = (struct use){ "ai", r };
        if (json_get(j, r, "live") >= 0) u[n++] = (struct use){ "live", r };
    }
    for (int i = 0; i < 2; i++) {
        int o = json_get(j, 0, part_names[i]), second = json_get(j, o, "backup");
        u[n++] = (struct use){ part_names[i], o };
        if (second >= 0) u[n++] = (struct use){ part_names[i], second };
    }
    return n;
}

int conf_take(const struct json *j, int obj, const char *key, int plain, char *out, size_t cap)
{
    int t = json_get(j, obj, key); out[0] = 0;
    if (t < 0 || json_type(j, t) == J_NULL) return 0;
    if (json_type(j, t) != J_STR || (size_t)(j->t[t].end - j->t[t].start) >= 6 * cap) return -1;
    char *big = malloc(6 * cap); int bad = !big;
    if (big) {
        json_str(j, t, big, 6 * cap); bad = strlen(big) >= cap;
        for (const char *c = big; !bad && *c; c++) bad = (unsigned char)*c < 0x20 || (plain && ((unsigned char)*c < 0x21 || (unsigned char)*c > 0x7e));
        if (!bad) strcpy(out, big);
        free(big);
    }
    return bad ? -1 : 0;
}
/* A key belongs to a service, which is its address: all that goes there uses it, and it goes nowhere else.  J has them in
 * "keys".  An entry may have one of its own instead (a second account): that key has a label in "keys", "own", and the
 * entry names it, wherever in the list it is.
 * Until 2026-12-26 each entry had its key in itself: the first one for an address is the service's then, another its
 * entry's own, whose label is its place among the uses of that file.  An entry that a save sends has a key just typed */
static int key_for(const struct json *j, int obj, const char *url, char *out, size_t cap)
{
    char at[256];
    if (!strcmp(service_url(j, obj, at, sizeof at), url) && !conf_take(j, obj, "key", 1, out, cap) && out[0]) return 1;
    out[0] = 0;
    return 0;
}
int key_at(const struct json *j, const char *url, char *out, size_t cap)        /* the service's.  1, or 0 and "" */
{
    struct use u[USES]; int n = conf_uses(j, u);
    JSON_EACH(j, json_get(j, 0, "keys"), k) if (json_get(j, k, "own") < 0 && key_for(j, k, url, out, cap)) return 1;
    for (int i = 0; i < n; i++) if (json_get(j, u[i].o, "own") < 0 && key_for(j, u[i].o, url, out, cap)) return 1;
    out[0] = 0;
    return 0;
}
int own_key(const struct json *j, const char *label, const char *url, char *out, size_t cap)        /* one that J has.  As key_at */
{
    struct use u[USES]; int n = conf_uses(j, u), i = atoi(label);
    JSON_EACH(j, json_get(j, 0, "keys"), k) if (json_streq(j, json_get(j, k, "own"), label)) return key_for(j, k, url, out, cap);
    out[0] = 0;
    return json_get(j, 0, "keys") < 0 && i >= 0 && i < n && key_for(j, u[i].o, url, out, cap);
}
const char *own_label(int o, char *out, size_t cap)     /* of O's own key, "" where it uses the service's */
{
    char url[256], key[KEY_MAX], all[KEY_MAX]; struct use u[USES]; int n = conf_uses(&conf, u), i = 0;
    if (conf_str(o, "own", "", out, cap)[0] || !key_for(&conf, o, service_url(&conf, o, url, sizeof url), key, sizeof key)) return out;
    key_at(&conf, url, all, sizeof all);
    if (strcmp(key, all)) { while (i < n && u[i].o != o) i++; snprintf(out, cap, "%d", i); }
    crypto_wipe(key, sizeof key); crypto_wipe(all, sizeof all);
    return out;
}
const char *service_key(int o, char *out, size_t cap)
{
    char url[256], own[20]; service_url(&conf, o, url, sizeof url);
    if (own_label(o, own, sizeof own)[0]) own_key(&conf, own, url, out, cap); else key_at(&conf, url, out, cap);
    return out;
}

const struct ai_service *ai_of(int o) { char u[256], api[24]; service_url(&conf, o, u, sizeof u); return ai_at(conf_str(o, "api", "openai", api, sizeof api), u); }
const struct speech_service *speech_of(int o) { char u[256]; return speech_at(service_url(&conf, o, u, sizeof u)); }
/* Where its models are listed: as for the AIs there, unless it is a service for speech alone */
const struct model_list *model_list_of(int o) { const struct model_list *l = speech_of(o)->list; return l ? l : ai_of(o)->list; }
/* O's service in catalog.json, "other": none that has PART there */
const char *id_in_catalog(int part, int o, char out[20]) { char u[256], api[24]; return catalog_at(conf_str(o, "api", "openai", api, sizeof api), service_url(&conf, o, u, sizeof u), jobs[part], out); }
/* Where O says what it is asked for as PART: a conversation has a place of its own in its AI's entry */
int entry_of(int part, int o) { return part == LIVE ? json_get(&conf, o, "live") : o; }
/* The catalog's suggestion for it: WHAT is "model" or "voice" */
const char *usual_of(int part, int o, const char *what, char *out, size_t cap)
{
    char id[20];
    if (part == LIVE) conf_str(entry_of(part, o), "service", "", id, sizeof id); else id_in_catalog(part, o, id);
    return catalog_name(id, jobs[part], what, out, cap);
}
/* It is for that very service, not for any that is made alike */
int its_own(int part, int o) { char id[20]; return part == LIVE || strcmp(id_in_catalog(part, o, id), "other"); }

/* ---------------------------------------------------------------- which AI: the request's first word */

static int word_char(unsigned char c) { return isalnum(c) || c >= 0x80 || c == '\''; }
const char *word_start(const char *s) { while (*s && !word_char((unsigned char)*s)) s++; return s; }
const char *after_name(const char *text, const char *name)
{
    text = word_start(text); name = word_start(name);
    if (!*name) return NULL;
    while (*name) {
        while (word_char((unsigned char)*name)) if (tolower((unsigned char)*name++) != tolower((unsigned char)*text++)) return NULL;
        if (word_char((unsigned char)*text)) return NULL;       /* "smart" is not "smartphone" */
        name = word_start(name); text = word_start(text);
    }
    return text;
}
/* The route TEXT names (its token in "routes"), else USUAL; *REST is what is left to ask.  "Alexa", "hey" and "ask"
 * before the name are passed over.  A name with nothing after it is the question itself */
int route_of(const char *text, int usual, const char **rest)
{
    static const char *const lead[] = { "alexa", "hey", "ask" };
    const char *t = text; int routes = json_get(&conf, 0, "routes");
    for (size_t i = 0; i < sizeof lead / sizeof *lead; i++) { const char *a = after_name(t, lead[i]); if (a && *a) t = a; }
    JSON_EACH(&conf, routes, r)
        JSON_EACH(&conf, json_get(&conf, r, "names"), k) {
            char name[64]; const char *a;
            if (json_str(&conf, k, name, sizeof name) && (a = after_name(t, name))) { *rest = *a ? a : text; return r; }
        }
    *rest = text;
    return usual;
}

/* A service may refuse a list that has a name twice */
static int put_name(struct buf *b, int k)
{
    char name[80]; struct buf one = { 0 }; int new; if (!json_str(&conf, k, name, sizeof name) || !name[0]) return 0;
    put_json(&one, name); b->bad |= one.bad; new = one.p && !(b->p && strcasestr(b->p, one.p));
    if (new) { if (b->n && b->p[b->n - 1] != '[') puts_(b, ","); puts_(b, one.p); }
    buf_free(&one);
    return new;
}
int ai_called(struct buf *b, int route) { int n = put_name(b, json_get(&conf, route, "title")); JSON_EACH(&conf, json_get(&conf, route, "names"), k) n += put_name(b, k); return n; }
int ai_names(struct buf *b) { int n = 0; JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) n += ai_called(b, r); return n; }

/* ROUTE's "live" settings while that is switched on, else -1 */
int live_of(int route)
{
    int l = json_get(&conf, route, "live");
    return json_bool(&conf, json_get(&conf, l, "on"), 0) ? l : -1;
}
int live_flag(int route, const char *key) { return json_bool(&conf, json_get(&conf, live_of(route), key), 0); }

/* The entry of the saved settings that WHAT names ("listen", "speak", either with "-backup", a route's number, that after
 * "live-", "connection-" and its number), -1 none */
int conf_entry(const char *what)
{
    if (!strcmp(what, "listen") || !strcmp(what, "speak")) return json_get(&conf, 0, what);
    if (!strcmp(what, "listen-backup")) return json_get(&conf, json_get(&conf, 0, "listen"), "backup");
    if (!strcmp(what, "speak-backup")) return json_get(&conf, json_get(&conf, 0, "speak"), "backup");
    int link = !strncmp(what, "connection-", 11); if (link) what += 11;
    if (!strncmp(what, "live-", 5)) what += 5;
    if (!isdigit((unsigned char)what[0])) return -1;
    int n = atoi(what), i = 0;
    JSON_EACH(&conf, json_get(&conf, 0, link ? "connections" : "routes"), r) if (i++ == n) return r;
    return -1;
}
