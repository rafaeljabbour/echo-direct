/* An answer that is read while the AI still writes it.  The request has a thread of its own, so that it goes on whatever the reader does meanwhile (it
 * speaks): a service does not wait long for one that does not read.  What comes are server-sent events, each a line "data: " with JSON; a server that knows
 * nothing of it sends the whole as always, and that is read as always.  Lock: `mu`, a leaf */
#include "ai.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_limit.h"

#define WHOLE_MAX (1024 * 1024)
#define REST_MS 200                         /* the answer is there: the end of the request that far, so that its connection can be used again */

struct ai_along {
    pthread_mutex_t mu; pthread_cond_t moved; pthread_t thread; int threaded;
    const struct ai_way *way; struct post p; const struct buf *body; volatile int stop;
    struct buf line, out; int plain, events, broke; struct fault why;     /* the thread's.  plain: no events; broke: the service ended it with WHY */
    struct ai_part part; int over, rc; struct fault f; long long at;       /* `mu`'s.  at: when something came last */
};

/* The service gave up in the middle, with 200 long gone.  It is brought to what the same would have been at once */
static void broke(struct ai_along *c, const struct json *j, int err)
{
    char type[80], code[80]; struct buf b = { 0 }; long long n = json_int(j, json_get(j, err, "code"), 0);
    json_str(j, json_get(j, err, "type"), type, sizeof type); json_str(j, json_get(j, err, "code"), code, sizeof code);
    puts_(&b, "{\"error\":"); wire_raw(&b, j, err); puts_(&b, "}");
    c->broke = 1; fault_is(&c->why, n >= 400 && n < 600 ? (int)n : strstr(type, "rate_limit") || strstr(code, "rate_limit") ? 429 : 500, b.p ? b.p : ""); buf_free(&b);
}
static int event(struct ai_along *c, const char *s, size_t n)
{
    struct json j = { 0 }; int err;
    while (n && *s == ' ') { s++; n--; }
    if (!n || (n >= 6 && !memcmp(s, "[DONE]", 6)) || json_parse(&j, s, n)) { json_free(&j); return 0; }
    pthread_mutex_lock(&c->mu); c->events = 1;
    if (json_type(&j, err = json_get(&j, 0, "error")) == J_OBJ || json_type(&j, err) == J_STR) broke(c, &j, err);
    else if (json_streq(&j, json_get(&j, 0, "type"), "error")) broke(c, &j, 0);
    else if (!c->part.done && (err = c->way->part(&j, &c->part)) >= 0) broke(c, &j, err);
    if (c->part.whole.n > WHOLE_MAX || c->part.text.n > WHOLE_MAX) { c->broke = 1; fault_is(&c->why, FAULT_ODD, "far too much"); }
    pthread_mutex_unlock(&c->mu); json_free(&j);
    return c->broke;
}
static int came(void *arg, const void *d, size_t n)
{
    struct ai_along *c = arg; const char *p = d, *e; int rc = 0;
    pthread_mutex_lock(&c->mu); c->at = limit_now(); pthread_mutex_unlock(&c->mu);
    for (; !rc && n && !(c->plain |= !c->line.n && (*p == '{' || *p == '[')) && (e = memchr(p, '\n', n)); n -= (size_t)(e + 1 - p), p = e + 1) {
        put(&c->line, p, (size_t)(e - p));
        while (c->line.n && c->line.p[c->line.n - 1] == '\r') c->line.p[--c->line.n] = 0;
        rc = !c->line.bad && c->line.n > 5 && !memcmp(c->line.p, "data:", 5) && event(c, c->line.p + 5, c->line.n - 5);
        c->line.n = 0;
    }
    if (!rc) put(&c->line, p, n);
    pthread_mutex_lock(&c->mu); pthread_cond_signal(&c->moved); pthread_mutex_unlock(&c->mu);
    return rc || c->line.bad || c->line.n > WHOLE_MAX;
}
static void *request(void *arg)
{
    struct ai_along *c = arg; struct fault f; int rc = wire_post(&c->p, c->body, &c->out, &f);
    pthread_mutex_lock(&c->mu);
    if (c->broke) { f = c->why; rc = -1; mask_key(f.said, strlen(f.said), c->p.key); }
    else if (!rc && c->plain) { buf_free(&c->part.whole); c->part.whole = c->line; c->line = (struct buf){ 0 }; }
    else if (!rc && !c->part.done) rc = c->events ? fault_is(&f, 0, "the answer broke off") : fault_is(&f, FAULT_ODD, "an answer that is no JSON");
    c->rc = rc; c->f = f; c->over = 1; pthread_cond_signal(&c->moved);
    pthread_mutex_unlock(&c->mu);
    return NULL;
}

struct ai_along *ai_along(const struct ai_way *way, const struct post *p, const struct buf *body)
{
    struct ai_along *c = calloc(1, sizeof *c); pthread_condattr_t a;
    if (!c) return NULL;
    pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(&c->moved, &a); pthread_condattr_destroy(&a); pthread_mutex_init(&c->mu, NULL);
    c->way = way; c->p = *p; c->body = body; c->at = limit_now(); c->p.stop = &c->stop; c->p.data = came; c->p.arg = c;
    c->threaded = !pthread_create(&c->thread, NULL, request, c);
    if (!c->threaded) request(c);           /* (then the whole answer is waited for) */
    return c;
}
static void until(struct ai_along *c, int ms)       /* mu held.  Something moves, or MS pass */
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += ms / 1000; t.tv_nsec += ms % 1000 * 1000000L; if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
    pthread_cond_timedwait(&c->moved, &c->mu, &t);
}
int ai_look(struct ai_along *c, struct buf *text, int *sure, long *silent_ms, int ms)
{
    pthread_mutex_lock(&c->mu);
    if (!c->over && !c->part.done && c->part.text.n == text->n) until(c, ms);
    text->n = 0; put(text, c->part.text.p ? c->part.text.p : "", c->part.text.n);
    int over = c->over || c->part.done; *sure = c->part.sure; *silent_ms = (long)(limit_now() - c->at);
    pthread_mutex_unlock(&c->mu);
    return over;
}
int ai_whole(struct ai_along *c, struct buf *out, struct fault *f)
{
    pthread_mutex_lock(&c->mu);
    for (long long end = limit_now() + (c->part.done ? REST_MS : 0); !c->over && limit_now() < end; ) until(c, 20);
    pthread_mutex_unlock(&c->mu);
    stop_set(&c->stop, 1); if (c->threaded) pthread_join(c->thread, NULL);
    int rc = c->broke || !c->part.done ? c->rc : 0;         /* (whatever happened to the connection after the answer) */
    *f = c->f; *out = rc ? c->out : c->part.whole; if (rc) c->out = (struct buf){ 0 }; else c->part.whole = (struct buf){ 0 };
    buf_free(&c->line); buf_free(&c->out); ai_part_free(&c->part);
    pthread_mutex_destroy(&c->mu); pthread_cond_destroy(&c->moved); free(c);
    return rc;
}
