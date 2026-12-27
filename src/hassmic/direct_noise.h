/* Sounds to sleep by, made on the Echo.  See direct_noise.c.  No lock held for any of these */
#ifndef DIRECT_NOISE_H
#define DIRECT_NOISE_H
#include <stdint.h>
#include "direct_player.h"

#define NOISES 5
extern const struct tune_source noise_source;
const char *noise_id(int i);                /* "white", "pink", "brown", "rain", "sea" */
const char *noise_name(int i);              /* as it is said and shown */
int  noise_named(const char *words);        /* which one WORDS mean, -1 none */
void noise_start(int i);                    /* it plays, and the next one is the one after it */
#endif
