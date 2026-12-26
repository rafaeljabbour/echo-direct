#include "direct_catalog.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_limit.h"
#include "direct_wire.h"
#include "json.h"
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

static const char *state_file(char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/catalog.json", d ? d : "/data/local/hassmic/state"); return out; }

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
static int put_job(struct buf *b, const struct json *j, int job)
{
    static const struct { const char *what; size_t cap; int many; } has[] = { { "model", 100, 0 }, { "models", 100, 1 }, { "voice", 64, 0 }, { "voices", 64, 1 } };
    for (size_t i = 0, k = 0; i < sizeof has / sizeof *has; i++) {
        int t = json_get(j, job, has[i].what), n = 0;
        if (t < 0 && i) continue;           /* (a model there must be) */
        puts_(b, k++ ? "," : "{"); put_json(b, has[i].what); puts_(b, has[i].many ? ":[" : ":");
        if (!has[i].many) { if (put_name(b, j, t, has[i].cap)) return -1; continue; }
        if (json_type(j, t) != J_ARR || json_len(j, t) > NAMES) return -1;
        JSON_EACH(j, t, x) { if (n++) puts_(b, ","); if (put_name(b, j, x, has[i].cap)) return -1; }
        puts_(b, "]");
    }
    puts_(b, "}");
    return 0;
}
/* The N bytes at S written anew into B, from what the built-in one has as well and nothing else: its version, its services, their jobs, and
 * for these names of plain characters.  0, or -1: something of that is odd.  So the worst that a wrong file can do is to suggest
 * a name that a service does not have */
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
            int new = json_get(&j, json_get(&j, its, service), job);        /* (a job that it does not have stays as it is here) */
            if (put_job(b, new < 0 ? &own : &j, new < 0 ? v : new)) goto out;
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
    char p[300], *s; size_t n; struct buf b = { 0 }; FILE *f;
    if (all.t || json_parse(&all, catalog_json, strlen(catalog_json))) return;
    if ((f = fopen(state_file(p, sizeof p), "rb"))) {
        if ((s = malloc(MOST + 1))) { n = fread(s, 1, MOST + 1, f); if (!checked(s, n, &b)) use(&b); free(s); }
        fclose(f); buf_free(&b);
    }
}
static int job_of(const char *service, const char *job) { load(); return all.t ? json_get(&all, json_get(&all, json_get(&all, 0, "services"), service), job) : -1; }
const char *catalog_name(const char *service, const char *job, const char *what, char *out, size_t cap)
{
    pthread_mutex_lock(&lock);
    int o = job_of(service, job); out[0] = 0;
    if (o >= 0) json_str(&all, json_get(&all, o, what), out, cap);
    pthread_mutex_unlock(&lock);
    return out;
}
void catalog_put(struct buf *b, const char *service, const char *job)
{
    pthread_mutex_lock(&lock);
    int o = job_of(service, job);
    if (o >= 0) put(b, all.s + all.t[o].start, (size_t)(all.t[o].end - all.t[o].start)); else puts_(b, "{}");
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
        statefile_write(state_file(p, sizeof p), 0644, text, strlen(text));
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
