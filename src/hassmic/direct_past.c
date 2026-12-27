#define _GNU_SOURCE                         /* strcasestr */
#include "direct_past.h"
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "clock.h"
#include "direct_limit.h"
#include "direct_talk.h"
#include "direct_state.h"
#include "statefile.h"

/* state/direct-past: a line for each question, {"at", "user", "you"}, "home" where it was said to an AI at home and "outside" where its question read text from outside (direct_talk.h), the oldest first.  state/direct-past-off is there while this is off */
#define DAYS 30
#define MOST 600                            /* lines; past them, or a day after the oldest is too old, the file is written anew with at most KEEP */
#define KEEP 500
#define FOUND 20                            /* for one look */
#define TEXT 700                            /* bytes of a question or an answer: its beginning */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static int count = -1; static long long oldest;                 /* of the file; -1: not read yet */

/* Every line, handed to EACH with its time (EACH NULL: only counted).  Lock held */
static void lines(void (*each)(void *arg, const char *line, const struct json *j, long long at), void *arg)
{
    char p[300], *line = NULL; size_t cap = 0; ssize_t n; FILE *f; state_path(p, sizeof p, "direct-past");
    count = 0; oldest = 0;
    if (!(f = fopen(p, "r"))) return;
    while ((n = getline(&line, &cap, f)) > 0) {
        struct json j = { 0 }; long long at;
        if (!json_parse(&j, line, (size_t)n) && (at = json_int(&j, json_get(&j, 0, "at"), 0)) > 0) { if (!count++) oldest = at; if (each) each(arg, line, &j, at); }     /* (a line cut by a power loss is none) */
        json_free(&j);
    }
    free(line); fclose(f);
}
int past_on(void) { char p[300]; state_path(p, sizeof p, "direct-past-off"); return access(p, F_OK) != 0; }
#define ASIDES 10
#define ASIDE_MS (24 * 3600 * 1000LL)
static struct aside { char kind[24], text[TEXT + 1], *more; long long at; int home, outside; } aside[ASIDES]; static int asides;       /* the oldest first; at: limit_now().  lock */
static void aside_drop(void) { free(aside[0].more); memmove(aside, aside + 1, sizeof *aside * (size_t)--asides); }       /* the oldest */
static int empty(void) { char p[300]; while (asides) aside_drop(); state_path(p, sizeof p, "direct-past"); count = 0; oldest = 0; return unlink(p) && !access(p, F_OK) ? -1 : 0; }
int past_switch(int on)
{
    char p[300]; state_path(p, sizeof p, "direct-past-off");
    pthread_mutex_lock(&lock);
    int rc = on ? unlink(p) && !past_on() ? -1 : 0 : statefile_write(p, 0600, "", 0);
    if (!on && empty()) rc = -1;
    pthread_mutex_unlock(&lock);
    return rc;
}
int past_forget(void)
{
    pthread_mutex_lock(&lock); int rc = empty(); pthread_mutex_unlock(&lock);
    return rc;
}

struct keeping { struct buf b; long long from; int skip; };
static void keep_line(void *arg, const char *line, const struct json *j, long long at)
{
    struct keeping *k = arg; (void)j;
    if (k->skip > 0) k->skip--; else if (at >= k->from) { puts_(&k->b, line); if (line[strlen(line) - 1] != '\n') puts_(&k->b, "\n"); }
}
static void trim(long long now)             /* lock held */
{
    char p[300]; struct keeping k = { .from = now - DAYS * 86400LL, .skip = count - KEEP }; state_path(p, sizeof p, "direct-past");
    lines(keep_line, &k);
    if (!k.b.bad) statefile_write(p, 0600, k.b.p ? k.b.p : "", k.b.n);
    buf_free(&k.b); count = -1;
}
static void shorten(char t[TEXT + 1], const char *s)
{
    size_t n = strlen(s);
    if (n > TEXT) n = whole_chars(s, TEXT);
    memcpy(t, s, n); t[n] = 0;
}
static void put_text(struct buf *b, const char *s) { char t[TEXT + 1]; shorten(t, s); put_json(b, t); }
void past_aside(const char *kind, const char *text, const char *more, int home, int outside)
{
    pthread_mutex_lock(&lock);
    if (past_on()) {
        if (asides == ASIDES) aside_drop();
        struct aside *x = &aside[asides++]; *x = (struct aside){ .more = more ? strdup(more) : NULL, .at = limit_now(), .home = home, .outside = outside }; snprintf(x->kind, sizeof x->kind, "%s", kind); shorten(x->text, text);
    }
    pthread_mutex_unlock(&lock);
}
/* Those that C's AI may have, the newest first */
static void put_asides(struct tool_call *c)
{
    struct buf *const b = c->b; char when[60]; struct tm tm; int n = 0; const long long now = limit_now();
    puts_(b, ",\"said_by_itself\":[");
    pthread_mutex_lock(&lock);
    for (int i = asides; i-- > 0; ) {
        const struct aside *x = &aside[i];
        if (now - x->at > ASIDE_MS || !talk_may(x->home, c->home)) continue;
        local_time(time(NULL) - (time_t)((now - x->at) / 1000), &tm); strftime(when, sizeof when, "%A %Y-%m-%d %H:%M", &tm);
        putf(b, "%s{\"when\":\"%s\",\"kind\":\"%s\",\"text\":", n++ ? "," : "", when, x->kind); put_json(b, x->text); if (x->more) puts_(b, x->more); puts_(b, "}"); c->outside |= x->outside;
    }
    pthread_mutex_unlock(&lock);
    puts_(b, "]");
}
void past_add(const char *q, const char *a, int home, int outside)
{
    struct buf b = { 0 }; char p[300]; long long now = time(NULL); state_path(p, sizeof p, "direct-past");
    if (!clock_synced() || !q[0]) return;
    putf(&b, "{\"at\":%lld,\"user\":", now); put_text(&b, q); puts_(&b, ",\"you\":"); put_text(&b, a); puts_(&b, home ? ",\"home\":true" : ""); puts_(&b, outside ? ",\"outside\":true}\n" : "}\n");
    pthread_mutex_lock(&lock);
    if (past_on() && !b.bad) {
        if (count < 0) lines(NULL, NULL);
        if (count >= MOST || (count && oldest < now - (DAYS + 1) * 86400LL)) trim(now);
        FILE *l = fopen(p, "rb"); int cut = l && !fseek(l, -1, SEEK_END) && fgetc(l) != '\n'; if (l) fclose(l);        /* (the power went in the middle of a line: this one is not to be part of it) */
        int fd = open(p, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600); FILE *f = fd < 0 ? NULL : fdopen(fd, "a");
        if (f) { if (cut) fputc('\n', f); fwrite(b.p, 1, b.n, f); fclose(f); if (count >= 0 && !count++) oldest = now; }
    }
    pthread_mutex_unlock(&lock);
    buf_free(&b);
}
void past_put(struct buf *b)
{
    pthread_mutex_lock(&lock);
    int on = past_on(); if (on && count < 0) lines(NULL, NULL);
    putf(b, "{\"on\":%s,\"count\":%d}", on ? "true" : "false", on ? count : 0);
    pthread_mutex_unlock(&lock);
}

/* ---------------------------------------------------------------- looked up */

/* The words only sort: "restaurant" was perhaps never said where somebody asked for good pasta, and the AI sees that better than a search does */
struct hit { long long at; int words, order, outside; char *q, *a; };
struct look { char word[8][40]; int words, n, all, home; long long from; struct hit hit[FOUND]; };
static int better(const struct hit *x, const struct hit *y) { return x->words != y->words ? x->words > y->words : x->order > y->order; }
static void look_line(void *arg, const char *line, const struct json *j, long long at)
{
    struct look *l = arg; static char q[TEXT * 2], a[TEXT * 2]; struct hit h = { .at = at, .order = l->all, .outside = json_bool(j, json_get(j, 0, "outside"), 0) }; (void)line;      /* (under the lock) */
    if (at < l->from || !talk_may(json_bool(j, json_get(j, 0, "home"), 0), l->home)) return;
    json_str(j, json_get(j, 0, "user"), q, sizeof q); json_str(j, json_get(j, 0, "you"), a, sizeof a);
    for (int i = 0; i < l->words; i++) h.words += strcasestr(q, l->word[i]) || strcasestr(a, l->word[i]);
    h.order = l->all++;
    int at_ = l->n < FOUND ? l->n : 0;      /* a free place, or that of the worst one */
    if (l->n == FOUND) { for (int i = 1; i < FOUND; i++) if (better(&l->hit[at_], &l->hit[i])) at_ = i; if (better(&l->hit[at_], &h)) return; free(l->hit[at_].q); free(l->hit[at_].a); } else l->n++;
    h.q = strdup(q); h.a = strdup(a); l->hit[at_] = h;
}
static int newest_first(const void *x, const void *y) { return ((const struct hit *)y)->order - ((const struct hit *)x)->order; }
void past_tool(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; static const char gaps[] = " \t\n,.;:?!\"'"; struct look l = { .home = c->home }; char s[300], *save, when[60]; struct tm tm; long long days = json_int(j, json_get(j, a, "days"), DAYS);
    json_str(j, json_get(j, a, "search"), s, sizeof s);
    for (char *w = strtok_r(s, gaps, &save); w && l.words < 8; w = strtok_r(NULL, gaps, &save)) if (strlen(w) > 2) snprintf(l.word[l.words++], sizeof *l.word, "%s", w);
    time_t now = time(NULL); local_time(now, &tm); tm.tm_hour = tm.tm_min = tm.tm_sec = 0; tm.tm_isdst = -1;
    tm.tm_mday -= days < 0 ? 0 : days > DAYS ? DAYS : (int)days; l.from = mktime(&tm);      /* 1: yesterday, from its midnight on */
    pthread_mutex_lock(&lock); lines(look_line, &l); pthread_mutex_unlock(&lock);
    qsort(l.hit, (size_t)l.n, sizeof *l.hit, newest_first);
    puts_(b, "{\"newest_first\":[");
    for (int i = 0; i < l.n; i++) {
        local_time((time_t)l.hit[i].at, &tm); strftime(when, sizeof when, "%A %Y-%m-%d %H:%M", &tm);
        putf(b, "%s{\"when\":\"%s\",\"user\":", i ? "," : "", when); put_json(b, l.hit[i].q ? l.hit[i].q : ""); puts_(b, ",\"you\":"); put_json(b, l.hit[i].a ? l.hit[i].a : ""); puts_(b, "}");
        c->outside |= l.hit[i].outside; free(l.hit[i].q); free(l.hit[i].a);
    }
    putf(b, "],\"left_out\":%d", l.all - l.n); put_asides(c); puts_(b, "}");
}
