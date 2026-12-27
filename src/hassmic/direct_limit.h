/* How long a question of direct mode may take: made once for each and handed down to all that is done for it.  And the clocks that direct mode counts by */
#ifndef DIRECT_LIMIT_H
#define DIRECT_LIMIT_H
#include <stdlib.h>
#include <time.h>

/* A flag that another thread sets to end something */
static inline void stop_set(volatile int *stop, int on) { __atomic_store_n(stop, on, __ATOMIC_RELAXED); }
static inline int stop_is(const volatile int *stop) { return stop && __atomic_load_n(stop, __ATOMIC_RELAXED); }

struct limit { const volatile int *stop; long long end; };     /* STOP: set by another thread, it is over at once; NULL: nobody does.  END: on limit_now's clock.  Where a NULL limit is given, there is none */

static inline long long limit_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static inline int limit_stopped(const struct limit *l) { return l && stop_is(l->stop); }
/* MS from now, or L's end when that is sooner */
static inline long long limit_end(const struct limit *l, long long ms) { long long e = limit_now() + ms; return l && l->end < e ? l->end : e; }
/* the seconds until END for http.h, whose 0 is no limit */
static inline int limit_s(long long end) { long long ms = end - limit_now(); return ms > 1000 ? (int)(ms / 1000) : 1; }

static inline int patience(int s)                  /* S seconds in ms; HASSMIC_DIRECT_PATIENCE: so many percent of it (tests) */
{
    const char *e = getenv("HASSMIC_DIRECT_PATIENCE"); int p = e ? atoi(e) : 0;
    return s * 10 * (p > 0 ? p : 100);
}
static inline time_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }      /* seconds that no change of the time of day moves */
#endif
