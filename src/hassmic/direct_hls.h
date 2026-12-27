/* A station that sends HLS: a list of short files that grows by one every few seconds.  See direct_hls.c */
#ifndef DIRECT_HLS_H
#define DIRECT_HLS_H
#include <stddef.h>
#include <stdint.h>

/* Who wants its sound */
struct hls_to {
    const volatile int *stop;                               /* set by another thread, it is over */
    const char *agent; int away;                            /* http.h */
    int (*sound)(void *arg, const uint8_t *p, size_t n);    /* the next bytes of it, AAC in ADTS frames or MP3, as a plain stream has them; it may wait.  Nonzero: no more */
    void *arg;
};

enum { HLS_DROPPED = 0, HLS_OVER = 1, HLS_NEVER = -1 };     /* ask again; SOUND or STOP ended it; it will not play here.  WHY says why, but for HLS_OVER */
/* The station whose list is at URL, as long as it lasts.  NEXT: the number of the file that comes next, kept by the caller from one connection to the other, -1 at first */
int hls_run(const char *url, long long *next, const struct hls_to *to, char *why, size_t cap);
#endif
