/* Speech at another speed and its own pitch (direct_stretch.c): sound in, sound out, in pieces of any size.  It knows nothing of where the
 * sound is from or goes to.  One struct for each thing that is said, its owner's; no lock, no memory of its own, nothing to free */
#ifndef DIRECT_STRETCH_H
#define DIRECT_STRETCH_H
#include <stddef.h>
#include <stdint.h>

#define STRETCH_MIN 50                      /* percent of the speed it was spoken at */
#define STRETCH_MAX 250
#define STRETCH_RATE 48000                  /* the most it can bend, from 8000 on, one channel or two; a file with more (96 kHz) passes as it is */
#define STRETCH_HOP(rate) ((rate) * 15 / 1000)
#define STRETCH_ROOM 4096                   /* frames: STRETCH_NEEDS of the highest rate, and some that are new */
struct stretch {
    int rate, ch, hop, reach, step;         /* in frames: what is put out at once; how far around its place the best fit is looked for, and in what steps at first */
    int n, next;                            /* frames in pcm; the one that would follow what was put out last */
    double want;                            /* where by the clock the next piece is from */
    int16_t pcm[STRETCH_ROOM * 2], one[STRETCH_ROOM];       /* one: both channels in one, to compare */
    float in[STRETCH_HOP(STRETCH_RATE)];    /* how a piece comes up */
};
typedef int stretch_out(void *arg, const int16_t *pcm, size_t frames);      /* nonzero: no more */

void stretch_begin(struct stretch *s, int rate, int ch);
/* FRAMES more, at PERCENT of their speed, which may be another one each time.  100: they pass as they are.  Nonzero: what OUT returned */
int  stretch_put(struct stretch *s, const int16_t *pcm, size_t frames, int percent, stretch_out *out, void *arg);
int  stretch_end(struct stretch *s, stretch_out *out, void *arg);       /* what waits still (50 ms at most); it can go on after it */
#endif
