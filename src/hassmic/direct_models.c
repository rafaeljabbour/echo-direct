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
typedef char voice[64];
static struct list { char base[256]; struct model *m; voice *v; int n, nv, reading; long long until; } lists[16]; static int turn;       /* (as many as the settings may name) */

static struct list *list_of(const char *base) { for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) if (base[0] && !strcmp(lists[i].base, base)) return &lists[i]; return NULL; }     /* lock held */

/* ---------------------------------------------------------------- reading it */

struct job { char base[256], key[400]; const struct model_list *l; };

/* K's KEY, or as others call it ELSE_ */
static int either(const struct json *j, int k, const char *key, const char *else_) { int t = json_get(j, k, key); return t < 0 || json_type(j, t) == J_NULL ? json_get(j, k, else_) : t; }
/* a name, without BEFORE: 0, or -1: it is none */
static int name_of(const struct json *j, int t, const char *before, char *out, size_t cap)
{
    char s[200]; size_t l = before ? strlen(before) : 0;
    if (json_type(j, t) != J_STR || j->t[t].end - j->t[t].start >= (int)sizeof s || !json_str(j, t, s, sizeof s)) return -1;
    if (!l || strncmp(s, before, l)) l = 0;
    const char *c = s + l; while (*c > ' ' && *c <= '~') c++;
    if (*c || !s[l] || strlen(s + l) >= cap) return -1;
    strcpy(out, s + l);
    return 0;
}
static long long day_of(const char *s)      /* "2026-09-21T..." in seconds, 0 none */
{
    struct tm t = { 0 };
    if (sscanf(s, "%4d-%2d-%2d", &t.tm_year, &t.tm_mon, &t.tm_mday) != 3) return 0;
    t.tm_year -= 1900; t.tm_mon--;
    return (long long)timegm(&t);
}
/* OpenAI's list and those made after it, Claude's and Gemini's */
static int parse(const struct buf *b, const char *before, struct model **out)
{
    struct json j = { 0 }; int n = 0; struct model *m = NULL; char s[40];
    if (b->p && !json_parse(&j, b->p, b->n) && (m = calloc(MOST, sizeof *m)))
        JSON_EACH(&j, either(&j, 0, "data", "models"), k) {
            if (n == MOST) break;
            struct model *x = &m[n];
            if (name_of(&j, either(&j, k, "id", "name"), before, x->id, sizeof x->id)) continue;
            json_str(&j, either(&j, k, "display_name", "displayName"), x->title, sizeof x->title);
            json_str(&j, either(&j, k, "shutdown_date", "retires_at"), x->ends, sizeof x->ends); x->stays = json_get(&j, k, "retires_at") >= 0;
            x->created = json_str(&j, json_get(&j, k, "created_at"), s, sizeof s) ? day_of(s) : json_int(&j, json_get(&j, k, "created"), 0);
            JSON_EACH(&j, json_get(&j, k, "supportedGenerationMethods"), w) x->does |= json_streq(&j, w, "generateContent") ? DOES_THINK : json_streq(&j, w, "bidiGenerateContent") ? DOES_LIVE : DOES_OTHER;
            n++;
        }
    json_free(&j);
    if (n) { struct model *less = realloc(m, (size_t)n * sizeof *m); *out = less ? less : m; } else free(m);
    return n;
}
/* Gemini's voices, those that everybody has: only they can be asked for in a conversation */
static int parse_voices(const struct buf *b, voice **out)
{
    struct json j = { 0 }; int n = 0, all; voice *v = NULL; char type[40];
    if (b->p && !json_parse(&j, b->p, b->n) && (all = json_len(&j, json_get(&j, 0, "voices"))) > 0 && (v = calloc((size_t)all, sizeof *v)))
        JSON_EACH(&j, json_get(&j, 0, "voices"), k)
            if ((!json_str(&j, json_get(&j, k, "type"), type, sizeof type) || strcasestr(type, "prebuilt")) && !name_of(&j, json_get(&j, k, "id"), NULL, v[n], sizeof *v)) n++;
    json_free(&j);
    if (n) *out = v; else free(v);
    return n;
}
static int get(const struct job *a, const char *path, struct buf *out)
{
    static const volatile int never = 0; char base[256]; struct fault f; size_t l = strlen(a->base), c = a->l->cut ? strlen(a->l->cut) : 0;
    if (l < c || strcmp(a->base + l - c, a->l->cut ? a->l->cut : "")) c = 0;
    snprintf(base, sizeof base, "%.*s", (int)(l - c), a->base);
    return wire_post(&(struct post){ .base = base, .path = path, .auth = a->l->auth, .key = a->key, .headers = a->l->headers, .connect_s = 8, .total_s = 30, .stop = &never }, NULL, out, &f);
}
static void *reader(void *arg)
{
    struct job *a = arg; struct buf out = { 0 }, says = { 0 }; struct model *m = NULL; voice *v = NULL;
    int n = get(a, a->l->path, &out) ? 0 : parse(&out, a->l->before, &m), nv = !n || !a->l->voices || get(a, a->l->voices, &says) ? 0 : parse_voices(&says, &v);
    buf_free(&out); buf_free(&says);
    pthread_mutex_lock(&lock);
    struct list *l = list_of(a->base);
    if (l) {
        l->reading = 0; l->until = limit_now() + (n ? FRESH_MS : AGAIN_MS);
        if (n) { free(l->m); l->m = m; l->n = n; m = NULL; }       /* (else what was known stays) */
        if (nv) { free(l->v); l->v = v; l->nv = nv; v = NULL; }
    }
    pthread_mutex_unlock(&lock);
    free(m); free(v); crypto_wipe(a, sizeof *a); free(a);
    return NULL;
}
void models_want(const char *base, const struct model_list *how, const char *key, int fresh)
{
    struct job *a = NULL; pthread_t t;
    pthread_mutex_lock(&lock);
    struct list *l = list_of(base);
    if (!l) {
        l = &lists[turn++ % (int)(sizeof lists / sizeof *lists)];
        free(l->m); free(l->v); memset(l, 0, sizeof *l); snprintf(l->base, sizeof l->base, "%s", base);
    }
    if (!l->reading && (fresh || l->until <= limit_now()) && (a = calloc(1, sizeof *a))) {
        snprintf(a->base, sizeof a->base, "%s", base); a->l = how; snprintf(a->key, sizeof a->key, "%s", key);
        if (pthread_create(&t, NULL, reader, a)) { crypto_wipe(a, sizeof *a); free(a); } else { pthread_detach(t); l->reading = 1; }
    }
    pthread_mutex_unlock(&lock);
}

/* ---------------------------------------------------------------- what it says */

static int past(const struct model *m)      /* its last day has come */
{
    char today[11]; struct tm tm; time_t t = time(NULL);
    if (!m->ends[0] || !clock_synced()) return 0;
    gmtime_r(&t, &tm); strftime(today, sizeof today, "%Y-%m-%d", &tm);
    return strcmp(today, m->ends) >= 0;
}
static int over(const struct model *m) { return past(m) && !m->stays; }
void models_put(struct buf *b, const char *base)
{
    pthread_mutex_lock(&lock);
    struct list *l = list_of(base);
    puts_(b, l && l->reading ? "{\"reading\":true,\"models\":[" : "{\"reading\":false,\"models\":[");
    for (int i = 0, k = 0; l && i < l->n; i++) {
        const struct model *m = &l->m[i];
        if (over(m)) continue;
        puts_(b, k++ ? ",{\"id\":" : "{\"id\":"); put_json(b, m->id);
        if (m->title[0]) { puts_(b, ",\"title\":"); put_json(b, m->title); }
        if (m->ends[0] && !past(m)) { puts_(b, ",\"ends\":"); put_json(b, m->ends); }
        if (m->created) putf(b, ",\"created\":%lld", m->created);
        if (m->does) putf(b, ",\"does\":[%s%s%s]", m->does & DOES_THINK ? "\"think\"" : "", (m->does & (DOES_THINK | DOES_LIVE)) == (DOES_THINK | DOES_LIVE) ? "," : "", m->does & DOES_LIVE ? "\"live\"" : "");
        puts_(b, "}");
    }
    puts_(b, "],\"voices\":[");
    for (int i = 0; l && i < l->nv; i++) { if (i) puts_(b, ","); put_json(b, l->v[i]); }
    puts_(b, "]}");
    pthread_mutex_unlock(&lock);
}
int models_get(const char *base, struct model **out)
{
    pthread_mutex_lock(&lock);
    struct list *l = list_of(base); int n = l ? l->n : 0;
    *out = n ? malloc((size_t)n * sizeof **out) : NULL;
    if (*out) memcpy(*out, l->m, (size_t)n * sizeof **out); else n = 0;
    pthread_mutex_unlock(&lock);
    return n;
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
static int same_kind(const char *a, const char *b) { int x = alike(a, b); return x && x == alike(b, b); }
int model_like(const char *base, const char *like, int does, int n, char *out, size_t cap)
{
    struct model *m; int all = models_get(base, &m), k = 0;
    for (int i = 0; i < all; i++) 
        if ((does == DOES_THINK ? same_kind(m[i].id, like) : alike(m[i].id, like) != 0) && !(does && m[i].does && !(m[i].does & does)) && !over(&m[i])) m[k++] = m[i];
    for (int i = 0; i <= n && i < k; i++) for (int c = i + 1; c < k; c++) if (better(&m[c], &m[i], like)) { struct model t = m[i]; m[i] = m[c]; m[c] = t; }
    if (n < k) snprintf(out, cap, "%s", m[n].id);
    free(m);
    return n < k;
}
