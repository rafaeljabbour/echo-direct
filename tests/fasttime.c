/* A month in minutes, for tests (LD_PRELOAD=build/fasttime.so, FASTTIME=<file>[:<slot>]; tests/fake_direct_month.py): the program it is loaded into lives by
 * a clock that runs so many times as fast, and that the test may set or put forward.  All waits follow it, so nothing in the program is
 * made for this, and a second is to every part of it what it always is to the others.
 *
 * FILE, shared with the test (struct shared): the test writes the clock, the program what malloc has given out, into its SLOT. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define S 1000000000LL
#define SLICE (20 * 1000000LL)              /* the longest real wait at a time: the clock may be put forward meanwhile */
/* ns.  Since boot: skipped + speed * (the computer's CLOCK_MONOTONIC, but no more than `until`, - began); the time of day: that + wall.
 * The test puts `until` on all the time: while a busy computer holds the test and its services up, the clock stands.  turn: odd while it does */
struct shared { _Atomic int64_t speed, began, skipped, wall, heap[4], until, turn; };
static struct shared none = { .speed = 1, .until = INT64_MAX }, *at = &none; static int slot;

__attribute__((constructor)) static void start(void)
{
    char p[300]; const char *e = getenv("FASTTIME"), *c; int fd;
    if (!e || strlen(e) >= sizeof p) return;
    strcpy(p, e); if ((c = strrchr(e, ':'))) { p[c - e] = 0; slot = atoi(c + 1) & 3; }
    if ((fd = open(p, O_RDWR | O_CLOEXEC)) < 0) return;
    void *m = mmap(NULL, sizeof *at, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m != MAP_FAILED) at = m;
    close(fd);
}
static int64_t real(void) { struct timespec t; syscall(SYS_clock_gettime, CLOCK_MONOTONIC, &t); return t.tv_sec * S + t.tv_nsec; }
static int64_t now(int wall)
{
    int64_t turn, ran;
    do { while ((turn = at->turn) & 1) sched_yield(); int64_t r = real(), until = at->until; ran = (r < until ? r : until) - at->began; } while (at->turn != turn);
    return at->skipped + at->speed * ran + (wall ? at->wall : 0);
}
static int is_wall(clockid_t c) { return c == CLOCK_REALTIME || c == CLOCK_REALTIME_COARSE; }
static struct timespec spec(int64_t ns) { return (struct timespec){ ns / S, ns % S }; }
/* what is left until END, as real time and no more than a slice; 0: it is over */
static int64_t slice(int64_t end, int wall) { int64_t l = end - now(wall); return l <= 0 ? 0 : l / at->speed + 1 < SLICE ? l / at->speed + 1 : SLICE; }

int clock_gettime(clockid_t c, struct timespec *t)
{
    if (!is_wall(c) && c != CLOCK_MONOTONIC && c != CLOCK_BOOTTIME && c != CLOCK_MONOTONIC_RAW && c != CLOCK_MONOTONIC_COARSE) return (int)syscall(SYS_clock_gettime, c, t);
    *t = spec(now(is_wall(c)));
    return 0;
}
time_t time(time_t *t) { time_t s = (time_t)(now(1) / S); if (t) *t = s; return s; }
int gettimeofday(struct timeval *restrict t, void *restrict z) { (void)z; int64_t n = now(1); t->tv_sec = n / S; t->tv_usec = n % S / 1000; return 0; }

static int wait_(int64_t ns)
{
    static _Atomic int64_t counted; int64_t end = now(0) + ns, l, r = real(), was = counted;
    if (r - was > S / 4 && atomic_compare_exchange_strong(&counted, &was, r)) { struct mallinfo2 m = mallinfo2(); at->heap[slot] = (int64_t)(m.uordblks + m.hblkhd); }
    while ((l = slice(end, 0))) { struct timespec t = spec(l); if (syscall(SYS_nanosleep, &t, NULL)) return -1; }
    return 0;
}
int nanosleep(const struct timespec *t, struct timespec *left) { if (left) *left = (struct timespec){ 0, 0 }; return wait_(t->tv_sec * S + t->tv_nsec); }
int usleep(useconds_t us) { return wait_(us * 1000LL); }
unsigned sleep(unsigned s) { int64_t end = now(0) + s * S; return wait_(s * S) ? (unsigned)((end - now(0)) / S) : 0; }

int poll(struct pollfd *f, nfds_t n, int ms)
{
    static int (*next)(struct pollfd *, nfds_t, const struct timespec *, const sigset_t *);
    if (!next) next = dlsym(RTLD_NEXT, "ppoll");
    if (ms <= 0) return next(f, n, ms ? NULL : &(struct timespec){ 0, 0 }, NULL);
    for (int64_t end = now(0) + ms * 1000000LL;;) { int64_t l = slice(end, 0); struct timespec t = spec(l); int r = next(f, n, &t, NULL); if (r || !l) return r; }
}
int __poll_chk(struct pollfd *f, nfds_t n, int ms, size_t room) { (void)room; return poll(f, n, ms); }

/* A wait by the time of day lasts longer when that is put back meanwhile, as Linux has it.  Between two slices a signal finds nobody
 * waiting: SIGNALS (by the condition's address) tells after the next one that there was one */
static _Atomic unsigned signals[256];
static _Atomic unsigned *signals_of(pthread_cond_t *c) { return &signals[(uintptr_t)c / 16 % 256]; }
#define SIGNAL(name) int name(pthread_cond_t *c) \
{ \
    static int (*next)(pthread_cond_t *); \
    if (!next) next = dlsym(RTLD_NEXT, #name); \
    ++*signals_of(c); \
    return next(c); \
}
SIGNAL(pthread_cond_signal)
SIGNAL(pthread_cond_broadcast)

int pthread_cond_timedwait(pthread_cond_t *restrict c, pthread_mutex_t *restrict m, const struct timespec *restrict t)
{
    static int (*next)(pthread_cond_t *, pthread_mutex_t *, clockid_t, const struct timespec *);
    int wall = !(c->__data.__wrefs & 2), r; int64_t l; unsigned before = *signals_of(c);        /* (2: glibc's mark of pthread_condattr_setclock) */
    if (!next) next = dlsym(RTLD_NEXT, "pthread_cond_clockwait");
    while ((l = slice(t->tv_sec * S + t->tv_nsec, wall))) {
        struct timespec end = spec(real() + l);
        if ((r = next(c, m, CLOCK_MONOTONIC, &end)) != ETIMEDOUT) return r;
        if (*signals_of(c) != before) return 0;
    }
    pthread_mutex_unlock(m); sched_yield(); pthread_mutex_lock(m);
    return ETIMEDOUT;
}

int setsockopt(int fd, int level, int name, const void *v, socklen_t n)
{
    struct timeval t;
    if (level == SOL_SOCKET && (name == SO_RCVTIMEO || name == SO_SNDTIMEO) && n == sizeof t) {
        memcpy(&t, v, n); int64_t us = (t.tv_sec * 1000000LL + t.tv_usec); if (us) us = us / at->speed + 1;
        t.tv_sec = us / 1000000; t.tv_usec = us % 1000000; v = &t;
    }
    return (int)syscall(SYS_setsockopt, fd, level, name, v, n);
}
