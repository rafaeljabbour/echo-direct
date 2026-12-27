/* What the Echo says by itself in direct mode, in the user's language: see direct_own.c.  The sentences are in direct_own_words.h and nowhere else */
#ifndef DIRECT_OWN_H
#define DIRECT_OWN_H
#include <stddef.h>
#include "direct_buf.h"
#define OWN(key, english) OWN_##key,
enum own { OWN_NONE,
#include "direct_own_words.h"
    OWN_COUNT };
#undef OWN
#define OWN_MAX 500                         /* bytes of a sentence, its places not filled: the longest is 121 letters, in Hindi 384 bytes */

/* WHAT into OUT, in the language of now, or in English while there is no good translation.  A and B: what its first and its other place get (NULL: nothing).
 * Too long, it is cut between two letters.  "" for OWN_NONE.  Any thread, any lock held */
const char *own_say(char *out, size_t cap, enum own what, const char *a, const char *b);

/* HEARD is one of the words that end a ring in the language of now (OWN_RING_ENDS, bounded), after the wake word WAKE or without it: 1.  Any thread */
int  own_ends(const char *heard, const char *wake);
/* its language of now into OUT, "" English */
void own_language(char out[20]);

/* LANGUAGE is spoken from now on, a code such as "es" or "pt-BR"; "" and "en...": English.  How many sentences are still to be translated */
int  own_want(const char *language);
/* For an AI: ABOUT is what it is told, LIST at most MOST of those sentences, LANGUAGE theirs.  How many, 0: none is missing */
int  own_task(int most, struct buf *about, struct buf *list, char language[20]);
/* Its ANSWER is not trusted: each sentence that can be used is kept, in state/ too, the others stay English.  How many were good */
int  own_take(const char *language, const char *answer);
void own_put(struct buf *b, int failed);    /* for the settings page: {language: "" for English, state: "ready", "preparing", "failed"} */
#endif
