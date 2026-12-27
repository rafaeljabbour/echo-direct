/* A set of short texts that all paired Echos have the same: what the AIs remember (direct_notes.c), and the lists (direct_lists.c).  Each is a file
 * in state/, and a row in direct_peers.c's table of what Echos share.
 *
 * A text is one entry wherever it is, whatever its capitals, and of two states the later one counts; so one that is gone stays known, or an Echo that was
 * off meanwhile would bring it back: not its text, only the mark that a text is known by */
#ifndef DIRECT_SHARED_H
#define DIRECT_SHARED_H
#include <pthread.h>
#include "direct_buf.h"
#include "json.h"

#define ENTRY_TEXT 200                      /* letters' bytes in one */
#define ENTRY_MARK 18                       /* "#" and 16 hex digits */
#define ENTRIES 400                         /* what other Echos had before they were paired is taken however full it is here: else two full ones never become one.  Of more all leave out the same, the oldest */
#define ENTRIES_GONE 1000                   /* the most that any set may ask for */
struct entry { int number, noticed, gone; long long at; char text[ENTRY_TEXT + 1], mark[ENTRY_MARK]; };      /* noticed: a note that an AI noticed by itself; of a list, what an AI put on it after text from outside (direct_lists.c) */

struct shared {
    const char *file, *name, *sum;          /* in state/; what the Echos call it to each other, and its sum */
    int noticed;                            /* noticed ones, at most (0: no limit); the oldest makes room */
    int gone;                               /* how many that are gone stay known, the last ones: an Echo that was off while more went brings the first of them back */
    pthread_mutex_t lock;                   /* a leaf.  Between shared_open and shared_close the rest is the caller's */
    struct entry e[ENTRIES + ENTRIES_GONE + 1]; int n, loaded;
};
#define SHARED(file_, name_, sum_, noticed_, gone_) { .file = file_, .name = name_, .sum = sum_, .noticed = noticed_, .gone = gone_, .lock = PTHREAD_MUTEX_INITIALIZER }

void shared_open(struct shared *s);
void shared_close(struct shared *s);
int  shared_keep(struct shared *s);         /* saved: 0, or -1 */
const char *shared_text(const char *text, char t[ENTRY_TEXT + 1]);      /* TEXT as it is kept.  NULL, or why it cannot be */
int  shared_find(const struct shared *s, const char *text);     /* also one that is gone; -1 none */
int  shared_count(const struct shared *s, int gone, int noticed, int *oldest);     /* those that are GONE, or are there; of these all or only the NOTICED.  *OLDEST: the one that changed first, on all Echos the same one */
struct entry *shared_add(struct shared *s, const char *text, int noticed);    /* one that is not there: the caller has looked, and has room */
void shared_changed(struct entry *e);
void shared_drop(struct shared *s, int i);  /* it goes.  (Another, long gone, may be forgotten with it: indexes change) */

/* For the other Echos: what tells two sets apart; into B those of ours that LIST (of J, another's; -1 nothing) does not have, or has as they were before, those
 * that are GONE too, up to about MOST bytes, 0 all: how many; and another's taken over, where they are later than ours */
#define SHARED_SUM 17
void shared_sum(struct shared *s, char out[SHARED_SUM]);
int  shared_give(struct shared *s, struct buf *b, const struct json *j, int list, int gone, size_t most);
void shared_take(struct shared *s, const struct json *j, int list);
#endif
