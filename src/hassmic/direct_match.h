/* Names as people say them, compared with names as directories write them */
#ifndef DIRECT_MATCH_H
#define DIRECT_MATCH_H
#include <stddef.h>
#include "direct_buf.h"

/* Words as they are compared: small letters, accents off, one space between them, numbers as digits ("Radio One" is
 * "Radio 1" too), "%" as people say it */
void fold(const char *in, char *out, size_t cap);
void squeeze(char *s);                                          /* the spaces out */
int  has_word(const char *spaced, const char *tight, const char *w);    /* a short word whole, a longer one also inside ("jazzfm91") */

struct said { char q[100], tight[100], word[8][32]; int n; };   /* q: folded; word: those that say which one is meant */
int  filler(const char *w, const char *const *fillers);         /* one of the words, up to a NULL, that say only what kind of thing it is */
void said_of(struct said *w, const char *words, const char *const *fillers);

void url_word(struct buf *b, const char *s);                    /* as a part of an address */
#endif
