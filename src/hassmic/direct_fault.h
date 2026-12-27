/* Why a service of direct mode gave no answer (direct_fault.c): its status and its own words become one of a few kinds of trouble, and for each the
 * Echo has a sentence.  Nothing here knows which service it was, or the settings.
 * `fault_said` is each thread's own: whoever asks a service reads there what it said of the last failure, until that thread asks again */
#ifndef DIRECT_FAULT_H
#define DIRECT_FAULT_H
#include "direct_buf.h"
#include "direct_own.h"
#include "direct_wire.h"

/* Why a service gave no answer, for the one who asked: said aloud, and shown on the settings page */
enum trouble { T_NONE, T_CUT, T_REACH, T_CERT, T_CLOCK, T_KEY, T_CREDIT, T_BUSY, T_MODEL, T_DOWN, T_SLOW, T_REFUSED, T_ODD, T_HERE, T_ROOM, T_KINDS };
/* Each one's word on the settings page and in state/direct-tried, and the Echo's sentence for it.  hears: of the service that listens, which has no name */
extern const struct trouble_word { const char *id; enum own say, hears; } troubles[T_KINDS];

extern __thread char fault_said[240];             /* what the service itself said of this thread's last failure */
enum trouble trouble_of(int status, const struct buf *b);       /* the HTTP STATUS and body of a refusal */
enum trouble fault_trouble(const struct fault *f);             /* what F means, for the one who asked */
enum trouble failed_with(const char *what, const struct fault *f, const struct buf *body);     /* the same for a request, and for the log, where it is called WHAT.  BODY: all that the server said, NULL what is in F */


/* What a service's own WORDS for a refusal are about: it may be asked once more without that, or with another.  No service has a code for these */
enum { WANTS_NO_STREAM = 1, WANTS_NO_EFFORT = 2, WANTS_NO_TOOLS = 4, WANTS_VOICE = 8, WANTS_LANGUAGE = 16, WANTS_SHORTER = 32 };
int  fault_wants(const char *words);
#endif
