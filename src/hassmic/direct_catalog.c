#include "direct_catalog.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_limit.h"
#include "direct_wire.h"
#include "json.h"
#include "direct_state.h"
#include "statefile.h"

/* Where the newest one is: the default branch of the repository that updates come from (keys/release.conf, or a fork's own) */
#ifndef REPO
#define REPO "rafaeljabbour/echo-direct"
#endif
static const char *address(void) { const char *e = getenv("HASSMIC_CATALOG"); return e ? e : "https://raw.githubusercontent.com/" REPO "/HEAD/catalog.json"; }
#define DAY_MS (24 * 3600 * 1000LL)
#define AGAIN_MS (10 * 60 * 1000LL)         /* nobody answered */
#define MOST (64 * 1024)                    /* bytes of it */
#define NAMES 60                            /* in a list */

extern const char catalog_json[];           /* build/catalog.c */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct json all; static char *text;  /* TEXT: what ALL points into, NULL for the built-in one */


/* ---------------------------------------------------------------- whether one that came may be used */

static int put_name(struct buf *b, const struct json *j, int t, size_t cap)
{
    char s[100]; const char *c = s;
    if (json_type(j, t) != J_STR || j->t[t].end - j->t[t].start >= (int)cap || !json_str(j, t, s, sizeof s)) return -1;
    if (!isalnum((unsigned char)*c)) return -1;
    while (isalnum((unsigned char)*c) || (*c && strchr("._:/-", *c))) c++;
    if (*c) return -1;
    put_json(b, s);
    return 0;
}
/* J's JOB: its names.  What else there is about it stays as OWN has it, the built-in one, at MINE */
static int put_job(struct buf *b, const struct json *j, int job, const struct json *own, int mine)
{
    enum { HAS = 4 };
    static const struct { const char *what; size_t cap; int many; } has[HAS] = { { "model", 100, 0 }, { "models", 100, 1 }, { "voice", 64, 0 }, { "voices", 64, 1 } };
    for (int i = 0, k = 0; i < HAS; i++) {
        int t = json_get(j, job, has[i].what), n = 0;
        if (t < 0 && i) continue;           /* (a model there must be) */
        puts_(b, k++ ? "," : "{"); put_json(b, has[i].what); puts_(b, has[i].many ? ":[" : ":");
        if (!has[i].many) { if (put_name(b, j, t, has[i].cap)) return -1; continue; }
        if (json_type(j, t) != J_ARR || json_len(j, t) > NAMES) return -1;
        JSON_EACH(j, t, x) { if (n++) puts_(b, ","); if (put_name(b, j, x, has[i].cap)) return -1; }
        puts_(b, "]");
    }
    for (int f = json_first(own, mine), v, i; f >= 0; f = json_next(own, mine, v)) {
        v = json_next(own, mine, f);
        for (i = 0; i < HAS && !json_streq(own, f, has[i].what); ) i++;
        if (i == HAS) { puts_(b, ","); wire_raw(b, own, f); puts_(b, ":"); wire_raw(b, own, v); }
    }
    puts_(b, "}");
    return 0;
}
/* The N bytes at S written anew into B, from what the built-in one has as well and nothing else: its version, its services, their jobs, and
 * for these names of plain characters.  All else (an address, a link, a note, how a job is asked for) stays the built-in one's.  0, or -1: something of that is odd.  So
 * the worst that a wrong file can do is to suggest a name that a service does not have: a key goes nowhere else for it */
static int checked(const char *s, size_t n, struct buf *b)
{
    struct json j = { 0 }, own = { 0 }; int rc = -1, k = 0;
    if (n > MOST || json_parse(&j, s, n) || json_parse(&own, catalog_json, strlen(catalog_json))) goto out;
    long long version = json_int(&own, json_get(&own, 0, "version"), 0);
    int mine = json_get(&own, 0, "services"), its = json_get(&j, 0, "services");
    if (json_int(&j, json_get(&j, 0, "version"), 0) != version) goto out;
    putf(b, "{\"version\":%lld,\"services\":{", version);
    for (int s_ = json_first(&own, mine), jobs; s_ >= 0; s_ = json_next(&own, mine, jobs)) {
        char service[20], job[20]; int m = 0; jobs = json_next(&own, mine, s_);
        json_str(&own, s_, service, sizeof service);
        if (k++) puts_(b, ",");
        put_json(b, service); puts_(b, ":{");
        for (int w = json_first(&own, jobs), v; w >= 0; w = json_next(&own, jobs, v)) {
            v = json_next(&own, jobs, w); json_str(&own, w, job, sizeof job);
            if (m++) puts_(b, ",");
            put_json(b, job); puts_(b, ":");
            if (json_type(&own, v) != J_OBJ) { wire_raw(b, &own, v); continue; }
            int new = json_get(&j, json_get(&j, its, service), job);        /* (a job that it does not have stays as it is here) */
            if (put_job(b, new < 0 ? &own : &j, new < 0 ? v : new, &own, v)) goto out;
        }
        puts_(b, "}");
    }
    puts_(b, "}}"); rc = b->bad ? -1 : 0;
out:
    json_free(&j); json_free(&own);
    return rc;
}
/* From now on B's, which is empty then.  1: it is another than before; lock held */
static int use(struct buf *b)
{
    struct json j = { 0 };
    if (!strcmp(b->p, text ? text : catalog_json) || json_parse(&j, b->p, b->n)) return 0;
    json_free(&all); free(text); all = j; text = b->p; *b = (struct buf){ 0 };
    return 1;
}

/* ---------------------------------------------------------------- what it says */

static void load(void)                      /* the last good one, else the built-in; lock held */
{
    char *s; size_t n; struct buf b = { 0 };
    if (all.t || json_parse(&all, catalog_json, strlen(catalog_json))) return;
    if ((s = state_read("catalog.json", &n)) && !checked(s, n, &b)) use(&b);
    free(s); buf_free(&b);
}
static int services(void) { load(); return all.t ? json_get(&all, 0, "services") : -1; }     /* lock held, as for the next two */
static const char *stand_in(const char *service)
{
    char name[40]; int n = snprintf(name, sizeof name, "HASSMIC_%s", service);
    for (int i = 0; i < n && i < (int)sizeof name; i++) name[i] = (char)toupper((unsigned char)name[i]);
    return getenv(name);
}
static int is_at(int s, const char *service, const char *base)
{
    const char *e = stand_in(service);
    return json_streq(&all, json_get(&all, s, "url"), base) || (e && !strcmp(e, base));
}
const char *catalog_at(const char *api, const char *base, const char *job, char out[20])
{
    pthread_mutex_lock(&lock);
    int top = services(), found = 0;
    for (int k = json_first(&all, top), s; k >= 0 && !found; k = json_next(&all, top, s)) {
        s = json_next(&all, top, k); json_str(&all, k, out, 20);
        int as = json_get(&all, s, "api");
        found = is_at(s, out, base) && (!api || as < 0 || json_streq(&all, as, api)) && (!job || json_get(&all, s, job) >= 0);
    }
    pthread_mutex_unlock(&lock);
    if (!found) strcpy(out, "other");
    return out;
}
const char *catalog_name(const char *service, const char *job, const char *what, char *out, size_t cap)
{
    pthread_mutex_lock(&lock);
    int o = json_get(&all, services(), service); out[0] = 0;
    if (job) o = json_get(&all, o, job);
    if (o >= 0) json_str(&all, json_get(&all, o, what), out, cap);
    pthread_mutex_unlock(&lock);
    return out;
}
const char *catalog_url(const char *service, char *out, size_t cap)
{
    const char *e = stand_in(service);
    if (e) snprintf(out, cap, "%s", e); else catalog_name(service, NULL, "url", out, cap);
    return out;
}
void catalog_put(struct buf *b)
{
    pthread_mutex_lock(&lock);
    int top = services(), n = 0; char id[20]; const char *e;
    puts_(b, "{");
    for (int k = json_first(&all, top), s; k >= 0; k = json_next(&all, top, s)) {
        s = json_next(&all, top, k); json_str(&all, k, id, sizeof id); e = stand_in(id);
        puts_(b, n++ ? "," : ""); put_json(b, id); puts_(b, ":");
        if (!e) { wire_raw(b, &all, s); continue; }
        puts_(b, "{\"url\":"); put_json(b, e);
        for (int f = json_first(&all, s), v; f >= 0; f = json_next(&all, s, v)) {
            v = json_next(&all, s, f); if (json_streq(&all, f, "url")) continue;
            puts_(b, ","); wire_raw(b, &all, f); puts_(b, ":"); wire_raw(b, &all, v);
        }
        puts_(b, "}");
    }
    puts_(b, "}");
    pthread_mutex_unlock(&lock);
}

/* ---------------------------------------------------------------- a newer one */

static int reading; static long long until;     /* lock */
static void *reader(void *arg)
{
    static const volatile int never = 0; struct buf out = { 0 }, b = { 0 }; struct fault f; char p[300]; (void)arg;
    int rc = wire_post(&(struct post){ .base = address(), .path = "", .key = "", .headers = (const char *const[]){ 0 }, .connect_s = 8, .total_s = 30, .stop = &never }, NULL, &out, &f);
    int bad = !rc && checked(out.p ? out.p : "", out.n, &b);
    if (bad) fprintf(stderr, "direct: the newest catalog.json cannot be used here: the names stay as they are\n");
    pthread_mutex_lock(&lock);
    load();
    if (!rc && !bad && use(&b)) {
        fprintf(stderr, "direct: a newer catalog.json: other models or voices are suggested now\n");
        state_path(p, sizeof p, "catalog.json"); statefile_write(p, 0644, text, strlen(text));
    }
    reading = 0; until = limit_now() + (rc && !f.status ? AGAIN_MS : DAY_MS);
    pthread_mutex_unlock(&lock);
    buf_free(&out); buf_free(&b);
    return NULL;
}
void catalog_want(void)
{
    pthread_t t;
    pthread_mutex_lock(&lock);
    if (!reading && until <= limit_now() && !pthread_create(&t, NULL, reader, NULL)) { pthread_detach(t); reading = 1; }
    pthread_mutex_unlock(&lock);
}
