/* The run (proto_direct.c) for the files that work in its name: the settings page (direct_page.c), whose tests ask a
 * service as a question does and whose save sets things going, and the reply (direct_reply.c).  The run's own state
 * stays in its file; what is named here says which lock it has */
#ifndef DIRECT_RUN_H
#define DIRECT_RUN_H
#include <stddef.h>
#include <stdint.h>
#include "direct_buf.h"
#include "direct_fault.h"
#include "direct_health.h"
#include "direct_tools.h"

#define RATE 16000                          /* of the microphone's sound */

/* ROUTE's answer to Q: to be freed, or NULL.  WHO: whose tools it has, 0 none.  EARLIER: the last turns are sent along.  ABOUT: its instructions,
 * NULL what every AI is told.  DID: what it did for it.  TRY_: only to see whether it answers: no tool is run.  MOST:
 * only to see how much it reads, so many tokens of an answer are enough.  read: the tokens it says it was sent, 0 unknown.
 * TELL: it is said while it is written, as far as that is possible; the answer is there in the end all the same */
struct question { const char *q; enum tool_user who; int earlier; const char *about; struct buf *did; int try_, most; struct telling *tell; char *answer; long long read; };

/* Connects to ROUTE's live service (TRY_: only that); FIRST or PCM is what the user said to begin with */
struct opening { const char *first; const int16_t *pcm; size_t n; int try_; };

extern const char prompt[], always[];       /* what an AI is told when the user wrote nothing, and what every AI is told */
extern __thread const volatile int *stopper;        /* ends this thread's request: the run's stop flag, until the thread sets one of its own */
extern __thread long long question_end;     /* the worker's question must be answered by then (limit_now's clock); 0: none runs, a request has its own time */
extern __thread int hurry;                  /* another service stands by: this one gets two seconds to pick up */
struct telling;
enum trouble with_names(int part, int o, enum trouble (*one)(int o, const struct names *n, void *arg), void *arg);
enum trouble think_as(int route, const struct names *names, void *arg);        /* for with_names: ARG is a struct question */
enum trouble live_as(int route, const struct names *names, void *arg);         /* for with_names: ARG is a struct opening */
enum trouble transcribe(int o, const int16_t *pcm, size_t n, char *text, size_t cap);      /* what O's service hears in N samples */
enum trouble voice_it(int o, const char *text, int (*data)(void *, const void *, size_t), void *arg);      /* TEXT in O's voice, as sound to DATA */

/* The request under way */
extern unsigned gen;                        /* core_lock: its number; what has another one is over */
extern volatile int stop_run;               /* it ends within 250 ms (http.h).  By stop_set and stop_is */
extern struct pace { long long end, heard, thought; } pace;        /* how long the parts of an answer took, for the log.  The worker's; end 0: nobody waits */
void colour(unsigned run, int home);        /* the ring's colour while the Echo thinks and speaks: where speech goes */

/* After a save, with the new settings loaded (conf) */
void models_look(int fresh);                /* the services' lists of models, in the background: about once a day, or FRESH now */
void own_set(void);                         /* the Echo's own sentences in the language set now */
void zone_tell(void);                       /* the time zone goes to root's main.sh */
void wake_apply(void);                      /* the wake word that is set is listened for */

void status_wake(struct buf *b);            /* for the status: the wake words there are, and which is set */
extern struct own_now { char hears[20]; int busy, tries; long long next; } own_now;        /* core_lock.  tries: the own sentences are not made yet */
#endif
