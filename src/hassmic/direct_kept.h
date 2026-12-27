/* What the Echo says when no voice can (direct_kept.c): a few of its own sentences as sound, made by the household's voice while it works and kept in state/.
 * Nothing here knows a service: whoever has a voice hands it over as a function, and says by sixteen bytes which voice that is.  Any thread, no lock held */
#ifndef DIRECT_KEPT_H
#define DIRECT_KEPT_H
#include <stddef.h>
#include <stdint.h>
#include "direct_buf.h"
#include "direct_fault.h"

#define KEPT_RATE 24000                     /* 16 bit, mono: as every voice gives it (speech.h) */
#define KEPT_S 30                           /* the longest sentence that is kept: a translation of 500 bytes is about that.  The usual one is 6 s, and 4 kB a second */

/* How many of them are not there as BY says them now: none are made while that is 0.  BY: whatever tells this voice from another (its service, its name, its model) */
int  kept_wants(const uint8_t by[16]);
/* Makes those, one after the other: VOICE gives TEXT as sound into PCM (KEPT_RATE; 0, or -1) and may take its time.  0: all are there now, -1: one was not made or not
 * kept, and what was there before it stays */
int  kept_make(const uint8_t by[16], int (*voice)(const char *text, struct buf *pcm));
/* The sentence for a voice that failed with T, whoever said it then: its sound into PCM, to be freed, and its words into WORDS.  0, or -1: none is kept */
int  kept_get(enum trouble t, struct buf *pcm, char *words, size_t cap);
#endif
