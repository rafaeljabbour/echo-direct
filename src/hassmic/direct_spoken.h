/* Written text as it is said: an AI writes marks, addresses and little pictures, and a voice reads them out ("asterisk asterisk").
 * It knows nothing of services, the network or the speaker */
#ifndef DIRECT_SPOKEN_H
#define DIRECT_SPOKEN_H
#include "direct_buf.h"
void spoken(struct buf *b, const char *written);        /* added to B: the words without the marks.  Nothing may be left of it (a lone emoji) */
/* The same into B, which is emptied, for a text that is still being written.  How many of B's bytes, whole sentences, stay as they are whatever comes (but for
 * a last full stop, when nothing comes that is said) */
size_t spoken_so_far(struct buf *b, const char *written);
/* Both once more for a screen: a line's end stays one, and no stop is put where a line has none.  Else it is the same text, so a place in the spoken one is, to a few
 * bytes, the same place in this */
void spoken_lines(struct buf *b, const char *written);
size_t spoken_lines_so_far(struct buf *b, const char *written);
/* The bytes of S that are said at once, MOST at most (4 or more): all of them, else up to the end of a sentence, else of a word, never inside a
 * character.  0 only for "" */
size_t spoken_piece(const char *s, size_t most);
size_t spoken_words(const char *s, size_t n);           /* the first N bytes of S without the word that is cut there */
size_t spoken_sentences(const char *s, size_t n);       /* the same without the sentence that is cut there: 0 when it is the first */
#endif
