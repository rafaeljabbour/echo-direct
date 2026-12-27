/* The player of direct mode: a list of things to play, one at a time.  See direct_player.c.  No lock held for any of
 * these */
#ifndef DIRECT_PLAYER_H
#define DIRECT_PLAYER_H
#include <stddef.h>
#include <stdint.h>
#include "direct_limit.h"

#define TUNES_MAX 20                        /* what a list holds: "next" goes through it */
struct place { long long byte, ms, size; int rate; };       /* in a file of SIZE bytes; rate: bytes a second, as it was so far.  0: not known */
struct tune {
    char id[40], name[120], url[1000];
    char own[60], cc[3], codec[8]; int kbps;                /* a station's; own: a favourite's name by its owner */
    char by[120]; long long date; int secs; struct place at;    /* an episode's: its show, how long it says it is, and where it goes on */
    int goes_on;                                            /* a file's: its end begins the next one in the list */
};

/* Who a list is from */
struct tune_source {
    int live;                               /* 1: a station, or a sound made here; 0: files, with a place and an end */
    int wakes;                              /* it is an alarm's sound (core_ring_music), and ends with that */
    void (*began)(const struct tune *t);    /* may be NULL.  its first sound; the player's thread, which must not wait */
    void (*left)(const struct tune *t, int ended);      /* may be NULL.  a file: T->at is where it stopped, or passes, once a minute; the same thread */
    void (*make)(const struct tune *t, int first, int16_t *o, int n);      /* NULL, or nothing is fetched: the next N samples, mono, at NOISE_RATE; the same thread.  FIRST: it begins */
};
#define NOISE_RATE 48000

enum { PLAYER_OFF, PLAYER_TUNING, PLAYER_PLAYING, PLAYER_AGAIN, PLAYER_PAUSED, PLAYER_FAILED };        /* AGAIN: it dropped, connecting again */
struct player_now { const struct tune_source *of; int state, on, has; struct tune tune; char why[160]; };         /* on: it plays or tries to; has: TUNE is the last one; why: of FAILED */

int  player_begin(void);                    /* its thread, asleep; -1: there is no player */
int  player_ready(void);
void player_start(const struct tune_source *of, const struct tune *t, int n, int at);
int  player_more(const struct tune_source *of, const struct tune *t, int n, const char *id);     /* another list around the one that it is at, ID, which plays on; 0: it is at another by now */
int  music_do(const char *what);            /* "pause", "play", "next" or "previous" to whatever plays here, the player or not; 0: nothing took it */
int  player_stop(void);                     /* 1: it was on */
int  player_skip(int dir);                  /* the next one in the list, 0: there is none */
int  player_go(void);                       /* goes on with the file that was stopped, 0: there is none */
int  player_seek(int secs);                 /* so far on in the file, or back; 0: that is after its end, or nothing to move in */
void player_now(struct player_now *n);
/* Waits up to MS until it is known whether it plays: 1 it does, 0 not known yet, -1 not (WHY).  T: which it is now */
int  player_settled(int ms, const struct limit *l, struct tune *t, char *why, size_t cap);
#endif
