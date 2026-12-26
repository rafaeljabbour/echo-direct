#include "direct_models.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "clock.h"
#include "direct_limit.h"
#include "direct_wire.h"
#include "../third_party/monocypher.h"

#define FRESH_MS (24 * 3600 * 1000LL)
#define AGAIN_MS (10 * 60 * 1000LL)         /* it could not be read */
#define MOST 2000

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct list { char base[256]; struct model *m; int n, reading; long long until; } lists[6]; static int turn;

static struct list *list_of(const char *base) { for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) if (base[0] && !strcmp(lists[i].base, base)) return &lists[i]; return NULL; }     /* lock held */

/* ---------------------------------------------------------------- reading it */

struct job { char base[256], auth[64], key[400]; };

static int parse(const struct buf *b, struct model **out)
{
    struct json j = { 0 }; int n = 0; struct model *m = NULL;
    if (b->p && !json_parse(&j, b->p, b->n) && (m = calloc(MOST, sizeof *m)))
        JSON_EACH(&j, json_get(&j, 0, "data"), k) {
            struct model *x = &m[n]; int id = json_get(&j, k, "id");
            if (n == MOST) break;
            if (json_type(&j, id) != J_STR || j.t[id].end - j.t[id].start >= (int)sizeof x->id || !json_str(&j, id, x->id, sizeof x->id) || !x->id[0]) continue;
            const char *c = x->id; while (*c > ' ' && *c <= '~') c++;
            if (*c) continue;
            json_str(&j, json_get(&j, k, "shutdown_date"), x->ends, sizeof x->ends); x->created = json_int(&j, json_get(&j, k, "created"), 0);
            n++;
        }
    json_free(&j);
    if (n) { struct model *less = realloc(m, (size_t)n * sizeof *m); *out = less ? less : m; } else free(m);
    return n;
}
static void *reader(void *arg)
{
    static const char *const none[] = { NULL }; static const volatile int never = 0;
    struct job *a = arg; struct buf out = { 0 }; struct fault f; struct model *m = NULL;
    int n = wire_post(&(struct post){ .base = a->base, .path = "/models", .auth = a->auth, .key = a->key, .headers = none, .connect_s = 8, .total_s = 30, .stop = &never }, NULL, &out, &f) ? 0 : parse(&out, &m);
    buf_free(&out);
    pthread_mutex_lock(&lock);
    struct list *l = list_of(a->base);
    if (l) {
        l->reading = 0; l->until = limit_now() + (n ? FRESH_MS : AGAIN_MS);
        if (n) { free(l->m); l->m = m; l->n = n; m = NULL; }       /* (else what was known stays) */
    }
    pthread_mutex_unlock(&lock);
    free(m); crypto_wipe(a, sizeof *a); free(a);
    return NULL;
}
void models_want(const char *base, const char *auth, const char *key, int fresh)
{
    struct job *a = NULL; pthread_t t;
    pthread_mutex_lock(&lock);
    struct list *l = list_of(base);
    if (!l) {
        l = &lists[turn++ % (int)(sizeof lists / sizeof *lists)];
        free(l->m); memset(l, 0, sizeof *l); snprintf(l->base, sizeof l->base, "%s", base);
    }
    if (!l->reading && (fresh || l->until <= limit_now()) && (a = calloc(1, sizeof *a))) {
        snprintf(a->base, sizeof a->base, "%s", base); snprintf(a->auth, sizeof a->auth, "%s", auth); snprintf(a->key, sizeof a->key, "%s", key);
        if (pthread_create(&t, NULL, reader, a)) { crypto_wipe(a, sizeof *a); free(a); } else { pthread_detach(t); l->reading = 1; }
    }
    pthread_mutex_unlock(&lock);
}

/* ---------------------------------------------------------------- what it says */

int models_get(const char *base, struct model **out)
{
    pthread_mutex_lock(&lock);
    struct list *l = list_of(base); int n = l ? l->n : 0;
    *out = n ? malloc((size_t)n * sizeof **out) : NULL;
    if (*out) memcpy(*out, l->m, (size_t)n * sizeof **out); else n = 0;
    pthread_mutex_unlock(&lock);
    return n;
}
static int over(const struct model *m)      /* its last day has come */
{
    char today[11]; struct tm tm; time_t t = time(NULL);
    if (!m->ends[0] || !clock_synced()) return 0;
    gmtime_r(&t, &tm); strftime(today, sizeof today, "%Y-%m-%d", &tm);
    return strcmp(today, m->ends) >= 0;
}
int model_ends(const char *base, const char *id, char out[11])
{
    struct model *m; int n = models_get(base, &m), is = 0; out[0] = 0;
    for (int i = 0; i < n; i++) if (!strcmp(m[i].id, id)) { memcpy(out, m[i].ends, sizeof m[i].ends); is = over(&m[i]); }
    free(m);
    return is;
}

/* How much the name A is like B: the words they share less those that only A has.  What begins with a digit is a version or
 * a date and says nothing of what a model is for.  0: they have nothing in common */
static int alike(const char *a, const char *b)
{
    int same = 0, more = 0;
    for (size_t l; *a; a += l + (a[l] != 0)) {
        int has = 0;
        if (!(l = strcspn(a, "-_/:. ")) || isdigit((unsigned char)*a)) continue;
        for (const char *w = b; *w && !has; ) { size_t k = strcspn(w, "-_/:. "); has = k == l && !strncasecmp(a, w, l); w += k + (w[k] != 0); }
        if (has) same++; else more++;
    }
    return same ? 100 + 2 * same - more : 0;
}
static int better(const struct model *a, const struct model *b, const char *like)
{
    int x = !strcmp(a->id, like) - !strcmp(b->id, like);
    if (!x) x = alike(a->id, like) - alike(b->id, like);
    if (!a->ends[0] != !b->ends[0]) x = !a->ends[0] ? 1 : -1;       /* (soon: whatever has a day) */
    return x ? x > 0 : a->created != b->created ? a->created > b->created : strlen(a->id) < strlen(b->id);
}
int model_like(const char *base, const char *like, int n, char *out, size_t cap)
{
    struct model *m; int all = models_get(base, &m), k = 0;
    for (int i = 0; i < all; i++) if (alike(m[i].id, like) && !over(&m[i])) m[k++] = m[i];
    for (int i = 0; i <= n && i < k; i++) for (int c = i + 1; c < k; c++) if (better(&m[c], &m[i], like)) { struct model t = m[i]; m[i] = m[c]; m[c] = t; }
    if (n < k) snprintf(out, cap, "%s", m[n].id);
    free(m);
    return n < k;
}
