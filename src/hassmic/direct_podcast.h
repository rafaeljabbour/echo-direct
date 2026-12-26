/* Podcasts in direct mode: found, played, and gone on with where somebody stopped.  See direct_podcast.c.  No lock
 * held for any of these */
#ifndef DIRECT_PODCAST_H
#define DIRECT_PODCAST_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "direct_player.h"

void podcast_begin(void);                   /* the places kept are read */
int  podcast_on(const struct player_now *n);        /* what the player has is an episode */
/* "play" the newest episode of the show WORDS mean, "resume" where somebody stopped (WORDS "": the show heard last),
 * "next" and "previous" the newer and the older episode, "seek" SECS on or back.  What came of it into B as JSON */
void podcast_do(const char *what, const char *words, int secs, const struct limit *l, struct buf *b);
#endif
