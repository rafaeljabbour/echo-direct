/* Says a text through the speaker while it is written, and knows what was heard of it (direct_reply.c).
 * A reply is one struct telling, which its caller owns: the worker's.  What the speaker has played of it is followed by a
 * thread of the reply's own, which ends with it */
#ifndef DIRECT_REPLY_H
#define DIRECT_REPLY_H
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include "direct_buf.h"
#include "direct_fault.h"

/* What is being said.  heard: the bytes of its sound that were played, which `listening` follows; cut: the wake word, the button or "stop" ended it */
struct speech {
    unsigned gen; int began, odd; char half; int more; atomic_size_t sent; atomic_int all; size_t heard; int cut;
    int screen; long text, sound, rate;      /* (core_lock) for the Show: at that byte of the answer the voice is after that byte of its sound, RATE bytes of sound for one of text */
};

/* s: what the voice gave of it.  o, then: who speaks, and who else could.  over: nothing more of it will be said: the voice failed (T), it is LEFT there after ten
 * minutes, or somebody cut it.  words: all that went to the voice, the first BEFORE bytes of it were of an earlier text; marks: where a piece of it ended.  at: how far
 * the text that is written now, as it is spoken, was given to the voice */
struct telling {
    unsigned run; int screen, on, over, left, asks, hears, o, then; enum trouble t; pthread_t ear;
    struct speech s; struct buf words, marks; size_t before, at;
};

enum tell { TELL_GROWS, TELL_SURE, TELL_BROKEN, TELL_ALL };     /* what is given is: the beginning, and a tool may be used after it; the beginning of the answer; all that came of it; the whole */

int  tell_more(struct telling *w, const char *written, enum tell how);       /* what of WRITTEN may be said now and was not yet.  1: nothing more of it will be said */
void tell_anew(struct telling *w);          /* what comes next is another text */
int  tell_began(const struct telling *w), tell_over(const struct telling *w);     /* something of it was said; nothing more of it will be */
/* The end of it: A is the whole of what was written last, NULL: nothing came of it, and SORRY is said instead.  1: something was
 * spoken, and the run ends with the playback.  LISTEN: when it ends in a question the user is heard without the wake word.
 * *HEARD, when given: what the user heard of it, "" nothing; to be freed, NULL: no memory */
int  tell_end(struct telling *w, const char *a, const char *sorry, int listen, char **heard);
int  reply_speak(unsigned run, const char *words);        /* WORDS, all at once, in the run RUN.  1: something was spoken */
int  reply_say(unsigned run, const char *text);         /* the same as the answer to a request, whose words go to the Show's screen too */
#endif
