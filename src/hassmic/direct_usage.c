#include "direct_usage.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "clock.h"
#include "direct_buf.h"
#include "statefile.h"

/* state/direct-usage: the month, then a line for each AI, "<questions> <seconds live> <name>", and those that begin with a word, which an older version
 * does not read: "asked <questions> <not answered> <had to wait>", "first <six counts>", "failed <times> <of them with no answer> <part> <what>",
 * "took <times> <usual ms> <part> <whose, or nothing>" */
#define MOST 16
#define FAILS 48                            /* as many as there are parts and kinds */
#define CLASSES 6                           /* of the wait for the first word: up to so many ms, and more */
#define LAST 32                             /* the last waits, in memory */
#define LAST_LEAST 10                       /* fewer say nothing of the usual */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct { char name[80]; long questions, live_s; } used[MOST]; static int n, loaded; static char month[8];
static struct { long asked, unanswered, waited, first[CLASSES]; } all;
static struct { char part[12], what[16]; long times, unanswered; } bad[FAILS]; static int bads;
static const int upto[CLASSES - 1] = { 1500, 2500, 4000, 6000, 10000 };
static int last[LAST]; static unsigned lasts;       /* how many there ever were */
/* What each part of the wait usually takes, with each service that did it; by "": the Echo's own.  Not a month's: a service is as fast in the next one.  In their order */
#define TOOK 24
static const char *const parts[] = { USAGE_PAUSE, USAGE_UPLOAD, USAGE_WORDS, USAGE_ANSWER, USAGE_VOICE, USAGE_SPEAKER };
static struct { char part[24], by[80]; long times, usual; } took[TOOK]; static int tooks;

static void state_path(char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/direct-usage", d ? d : "/data/local/hassmic/state"); }

static void load(void)
{
    char p[300], line[160]; FILE *f; state_path(p, sizeof p);
    loaded = 1;
    if (!(f = fopen(p, "r"))) return;
    if (fgets(line, sizeof line, f)) sscanf(line, "%7s", month);
    while (fgets(line, sizeof line, f)) {
        long *c = all.first;
        if (n < MOST && sscanf(line, "%ld %ld %79[^\n]", &used[n].questions, &used[n].live_s, used[n].name) == 3) n++;
        else if (tooks < TOOK && (memset(&took[tooks], 0, sizeof *took), sscanf(line, "took %ld %ld %23s %79[^\n]", &took[tooks].times, &took[tooks].usual, took[tooks].part, took[tooks].by)) >= 3) tooks++;
        else if (bads < FAILS && sscanf(line, "failed %ld %ld %11s %15s", &bad[bads].times, &bad[bads].unanswered, bad[bads].part, bad[bads].what) == 4) bads++;
        else if (sscanf(line, "asked %ld %ld %ld", &all.asked, &all.unanswered, &all.waited) < 1) sscanf(line, "first %ld %ld %ld %ld %ld %ld", c, c + 1, c + 2, c + 3, c + 4, c + 5);
    }
    fclose(f);
}
static int this_month(void)                 /* what is there is this month's, an older one's is gone.  0: nobody knows the month; lock held */
{
    char now[8]; struct tm tm;
    if (!clock_synced()) return 0;
    if (!loaded) load();
    local_time(time(NULL), &tm); strftime(now, sizeof now, "%Y-%m", &tm);
    if (strcmp(now, month)) { strcpy(month, now); n = bads = 0; memset(&all, 0, sizeof all); }
    return 1;
}
static void save(void)                      /* lock held */
{
    char p[300]; struct buf b = { 0 };
    putf(&b, "%s\n", month);
    for (int i = 0; i < n; i++) putf(&b, "%ld %ld %s\n", used[i].questions, used[i].live_s, used[i].name);
    if (all.asked) {
        putf(&b, "asked %ld %ld %ld\nfirst", all.asked, all.unanswered, all.waited);
        for (int i = 0; i < CLASSES; i++) putf(&b, " %ld", all.first[i]);
        puts_(&b, "\n");
    }
    for (int i = 0; i < bads; i++) putf(&b, "failed %ld %ld %s %s\n", bad[i].times, bad[i].unanswered, bad[i].part, bad[i].what);
    for (int i = 0; i < tooks; i++) putf(&b, "took %ld %ld %s %s\n", took[i].times, took[i].usual, took[i].part, took[i].by);
    state_path(p, sizeof p);
    if (!b.bad) statefile_write(p, 0600, b.p, b.n);
    buf_free(&b);
}
static void add(const char *name, int questions, long live_s)       /* lock held */
{
    int i = 0;
    while (i < n && strcmp(used[i].name, name)) i++;
    if (i == MOST) i--;                     /* (more names in a month than there can be AIs: the least used makes room) */
    if (i == n || strcmp(used[i].name, name)) { memset(&used[i], 0, sizeof *used); snprintf(used[i].name, sizeof used->name, "%s", name); if (i == n) n++; }
    used[i].questions += questions; used[i].live_s += live_s;
    for (; i && used[i].questions + used[i].live_s / 60 > used[i - 1].questions + used[i - 1].live_s / 60; i--) { __typeof__(*used) x = used[i]; used[i] = used[i - 1]; used[i - 1] = x; }
}
static void fail(const char *part, const char *what, int times, int unanswered)     /* lock held */
{
    int i = 0;
    while (i < bads && (strcmp(bad[i].part, part) || strcmp(bad[i].what, what))) i++;
    if (i == FAILS) return;
    if (i == bads) { memset(&bad[i], 0, sizeof *bad); snprintf(bad[i].part, sizeof bad->part, "%s", part); snprintf(bad[i].what, sizeof bad->what, "%s", what); bads++; }
    bad[i].times += times; bad[i].unanswered += unanswered;
}
void usage_add(const char *name, int questions, long live_s)
{
    pthread_mutex_lock(&lock);
    if (this_month()) { add(name, questions, live_s); save(); }
    pthread_mutex_unlock(&lock);
}
void usage_asked(const char *name, long first_ms, int waited, const char *part, const char *what)
{
    int i = 0;
    pthread_mutex_lock(&lock);
    if (this_month()) {
        if (name) add(name, 1, 0);
        all.asked++; all.waited += waited;
        if (what) { all.unanswered++; fail(part, what, 0, 1); }
        if (first_ms > 0) { while (i < CLASSES - 1 && first_ms > upto[i]) i++; all.first[i]++; last[lasts++ % LAST] = (int)first_ms; }
        save();
    }
    pthread_mutex_unlock(&lock);
}
void usage_failed(const char *part, const char *what)
{
    pthread_mutex_lock(&lock);
    if (this_month()) fail(part, what, 1, 0);
    pthread_mutex_unlock(&lock);
}
/* One time moves the usual by a quarter, and counts for three times the usual at most: a service that hung once is not a slow one */
void usage_took(const char *part, const char *by, long ms)
{
    int i = 0, least = 0;
    if (ms < 0) return;
    pthread_mutex_lock(&lock);
    if (this_month()) {
        while (i < tooks && (strcmp(took[i].part, part) || strcmp(took[i].by, by))) i++;
        if (i == TOOK) { for (int k = 1; k < TOOK; k++) if (took[k].times < took[least].times) least = k; i = least; }       /* (more than there can be: the least seen makes room) */
        if (i == tooks || strcmp(took[i].part, part) || strcmp(took[i].by, by)) {
            memset(&took[i], 0, sizeof *took); snprintf(took[i].part, sizeof took->part, "%s", part); snprintf(took[i].by, sizeof took->by, "%s", by); if (i == tooks) tooks++;
        }
        const long u = took[i].usual;
        took[i].usual = !took[i].times++ ? ms : (3 * u + (ms < 3 * u ? ms : 3 * u) + 2) / 4;
    }
    pthread_mutex_unlock(&lock);
}
void usage_put(struct buf *b)
{
    pthread_mutex_lock(&lock);
    puts_(b, "[");
    for (int i = 0, all = this_month() ? n : 0; i < all; i++) {
        puts_(b, i ? ",{\"name\":" : "{\"name\":"); put_json(b, used[i].name);
        putf(b, ",\"questions\":%ld,\"live_s\":%ld}", used[i].questions, used[i].live_s);
    }
    puts_(b, "]");
    pthread_mutex_unlock(&lock);
}

static int by_size(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
/* The usual wait: the middle one of the last, or the class that the month's middle one is in, as [from, to] in ms; 0: no such end.  Lock held */
static void put_usual(struct buf *b)
{
    int l[LAST], m = lasts < LAST ? (int)lasts : LAST, i = 0; long sum = 0, half = 0;
    if (m >= LAST_LEAST) { memcpy(l, last, sizeof l); qsort(l, (size_t)m, sizeof *l, by_size); putf(b, "[%d,%d]", l[m / 2], l[m / 2]); return; }
    for (int k = 0; k < CLASSES; k++) sum += all.first[k];
    if (!sum) { puts_(b, "[]"); return; }
    while ((half += all.first[i]) * 2 <= sum) i++;
    putf(b, "[%d,%d]", i ? upto[i - 1] : 0, i < CLASSES - 1 ? upto[i] : 0);
}
void usage_counts(struct buf *b, int each)
{
    pthread_mutex_lock(&lock);
    this_month();
    putf(b, "{\"questions\":%ld,\"unanswered\":%ld,\"waited\":%ld,\"usual_first_word_ms\":", all.asked, all.unanswered, all.waited); put_usual(b);
    puts_(b, ",\"failed\":[");
    for (int i = 0; i < bads; i++) {
        puts_(b, i ? ",{\"part\":" : "{\"part\":"); put_json(b, bad[i].part); puts_(b, ",\"what\":"); put_json(b, bad[i].what);
        putf(b, ",\"times\":%ld,\"unanswered\":%ld}", bad[i].times, bad[i].unanswered);
    }
    puts_(b, "],\"wait_parts\":[");
    for (size_t k = 0, some = 0; k < sizeof parts / sizeof *parts; k++)
        for (int i = 0; i < tooks; i++) if (!strcmp(took[i].part, parts[k])) {
            puts_(b, some++ ? ",{\"part\":" : "{\"part\":"); put_json(b, took[i].part); if (took[i].by[0]) { puts_(b, ",\"by\":"); put_json(b, took[i].by); }
            putf(b, ",\"usual_ms\":%ld,\"times\":%ld}", took[i].usual, took[i].times);
        }
    puts_(b, "]");
    if (each) {
        puts_(b, ",\"first\":["); for (int i = 0; i < CLASSES; i++) putf(b, i ? ",%ld" : "%ld", all.first[i]);
        puts_(b, "],\"last\":["); for (unsigned i = lasts > LAST ? lasts - LAST : 0, k = 0; i < lasts; i++, k++) putf(b, k ? ",%d" : "%d", last[i % LAST]);
        puts_(b, "]");
    }
    puts_(b, "}");
    pthread_mutex_unlock(&lock);
}
