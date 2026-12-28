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

struct telling;
/* What is being said.  heard: the bytes of its sound that were played, which `listening` follows; cut: the wake word, the button or "stop" ended it.
 * by: whose service says the piece under way (speech_name); at: when its first sound went to the speaker, for how long that took to take it.
 * All bytes of sound here are as they are heard, at SPEED (direct_speed.h) */
struct speech {
    unsigned gen; int began, odd; char half; int more, speed; atomic_size_t sent; atomic_int all; size_t heard; int cut;
    char by[20]; atomic_llong at;
    struct telling *held;                   /* its sound waits for what the AI does after these words (tell_more); NULL: it is played as it comes */
    int screen; long text, sound, rate;      /* (core_lock) for the Show: at that byte of the answer the voice is after that byte of its sound, RATE bytes of sound for one of text */
    char *show;                             /* the answer's words for the Show, which wait for the first sound: the request is still open (run_sure) */
};

/* s: what the voice gave of it.  o, then: who speaks, and who else could.  over: nothing more of it will be said: the voice failed (T), it is LEFT there after ten
 * minutes, or somebody cut it.  words: all that went to the voice, the first BEFORE bytes of it were of an earlier text; marks: where a piece of it ended.  at: how far
 * the text that is written now, as it is spoken, was given to the voice */
struct telling {
    unsigned run; int screen, on, over, left, asks, hears, o, then; enum trouble t; pthread_t ear;
    struct speech s; struct buf words, marks; size_t before, at;
    char *unsaid; int broken;               /* tell_cut: its writing was cut as well, and that much of it had not gone to the voice */
    /* While its AI still writes: what it wrote so far into TEXT, after a moment's wait for more.  1: it uses no tool after that, -1: it is over otherwise (a tool, a refusal,
     * a stop, nothing for too long), 0: nobody knows yet.  NULL: nobody can tell.  tried: once in this text; ahead: the written text that it was tried with */
    int (*writes)(void *arg, struct buf *text); void *writer; int tried; const char *ahead;
    int unasked, kept;                      /* the Echo says it by itself, so where no voice can, nothing is said in its place; tell_end: the kept sentence for that was (direct_kept.h) */
    int as_is;                              /* it is no AI's writing, so it has no marks: every sign of it goes to the voice.  A struck-out word is one that a program wrote, and whoever allows something has to hear it */
};

enum tell { TELL_GROWS, TELL_SURE, TELL_BROKEN, TELL_ALL };     /* what is given is: the beginning, and a tool may be used after it; the beginning of the answer; all that came of it; the whole */

int  tell_more(struct telling *w, const char *written, enum tell how);       /* what of WRITTEN may be said now and was not yet.  1: nothing more of it will be said */
void tell_anew(struct telling *w);          /* what comes next is another text */
void tell_cut(struct telling *w, const char *written);      /* the writing of WRITTEN was cut with the voice: what had not gone to the voice is kept for the end, in case the cut was for nothing */
int  tell_began(const struct telling *w), tell_over(const struct telling *w);     /* something of it was said; nothing more of it will be */
/* The end of it: A is the whole of what was written last, NULL: nothing came of it, and SORRY is said instead.  1: something was
 * spoken, and the run ends with the playback: of it, or, where no voice said any of it, the Echo's kept sentence for why (w->kept).  LISTEN: when it ends in a question the user is heard without the wake word.
 * *HEARD, when given: what the user heard of it, "" nothing; to be freed, NULL: no memory */
int  tell_end(struct telling *w, const char *a, const char *sorry, int listen, char **heard);
int  reply_asks(const char *text);           /* it ends in a question */
int  reply_say(unsigned run, const char *text);         /* TEXT, all at once, in the run RUN, and on the Show's screen.  1: something was spoken */
#endif
