#include "direct_usage.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "clock.h"
#include "direct_buf.h"
#include "statefile.h"

/* state/direct-usage: the month, then a line for each AI, "<questions> <seconds live> <name>" */
#define MOST 16
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct { char name[80]; long questions, live_s; } used[MOST]; static int n, loaded; static char month[8];

static void state_path(char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/direct-usage", d ? d : "/data/local/hassmic/state"); }

static void load(void)
{
    char p[300], line[160]; FILE *f; state_path(p, sizeof p);
    loaded = 1;
    if (!(f = fopen(p, "r"))) return;
    if (fgets(line, sizeof line, f)) sscanf(line, "%7s", month);
    while (n < MOST && fgets(line, sizeof line, f)) n += sscanf(line, "%ld %ld %79[^\n]", &used[n].questions, &used[n].live_s, used[n].name) == 3;
    fclose(f);
}
static int this_month(void)                 /* what is there is this month's, an older one's is gone.  0: nobody knows the month; lock held */
{
    char now[8]; struct tm tm; time_t t = time(NULL);
    if (!clock_synced()) return 0;
    if (!loaded) load();
    tzset(); localtime_r(&t, &tm); strftime(now, sizeof now, "%Y-%m", &tm);
    if (strcmp(now, month)) { strcpy(month, now); n = 0; }
    return 1;
}
void usage_add(const char *name, int questions, long live_s)
{
    char p[300]; struct buf b = { 0 }; int i = 0;
    pthread_mutex_lock(&lock);
    if (this_month()) {
        while (i < n && strcmp(used[i].name, name)) i++;
        if (i == MOST) i--;                 /* (more names in a month than there can be AIs: the least used makes room) */
        if (i == n || strcmp(used[i].name, name)) { memset(&used[i], 0, sizeof *used); snprintf(used[i].name, sizeof used->name, "%s", name); if (i == n) n++; }
        used[i].questions += questions; used[i].live_s += live_s;
        for (; i && used[i].questions + used[i].live_s / 60 > used[i - 1].questions + used[i - 1].live_s / 60; i--) { __typeof__(*used) x = used[i]; used[i] = used[i - 1]; used[i - 1] = x; }
        putf(&b, "%s\n", month);
        for (i = 0; i < n; i++) putf(&b, "%ld %ld %s\n", used[i].questions, used[i].live_s, used[i].name);
        state_path(p, sizeof p);
        if (!b.bad) statefile_write(p, 0600, b.p, b.n);
        buf_free(&b);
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
