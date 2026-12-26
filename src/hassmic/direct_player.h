/* The player of direct mode: a list of things to play, one at a time.  See direct_player.c.  No lock held for any of
 * these */
#ifndef DIRECT_PLAYER_H
#define DIRECT_PLAYER_H
#include "direct_limit.h"

#define TUNES_MAX 12                        /* what a list holds: "next" goes through it */
struct tune { char id[40], name[120], own[60], url[600], cc[3], codec[8]; int kbps; };     /* own: a favourite's name by its owner */

/* Who a list is from */
struct tune_source {
    void (*began)(const struct tune *t);    /* its first sound; the player's thread, which must not wait */
};

enum { PLAYER_OFF, PLAYER_TUNING, PLAYER_PLAYING, PLAYER_AGAIN, PLAYER_PAUSED, PLAYER_FAILED };        /* AGAIN: it dropped, connecting again */
struct player_now { int state, on, has; struct tune tune; char why[160]; };         /* on: it plays or tries to; has: TUNE is the last one; why: of FAILED */

int  player_begin(void);                    /* its thread, asleep; -1: there is no player */
int  player_ready(void);
void player_start(const struct tune_source *of, const struct tune *t, int n, int at);
int  player_stop(void);                     /* 1: it was on */
int  player_skip(int dir);                  /* the next one in the list, 0: there is none */
void player_now(struct player_now *n);
/* Waits up to MS until it is known whether it plays: 1 it does, 0 not known yet, -1 not (WHY).  T: which it is now */
int  player_settled(int ms, const struct limit *l, struct tune *t, char *why, size_t cap);
#endif
