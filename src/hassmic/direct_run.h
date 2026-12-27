/* The run (proto_direct.c) for the files that work in its name: the save (direct_save.c), which sets
 * things going, the question (direct_ask.c) and the reply (direct_reply.c).  The run's own state stays in its file;
 * what is named here says which lock it has */
#ifndef DIRECT_RUN_H
#define DIRECT_RUN_H
#include <stddef.h>
#include <stdint.h>
#include "direct_buf.h"
#include "direct_fault.h"
#include "direct_health.h"
#include "direct_tools.h"

/* Connects to ROUTE's live service (TRY_: only that); FIRST or PCM is what the user said to begin with */
struct opening { const char *first; const int16_t *pcm; size_t n; int try_; };

enum trouble live_as(int route, const struct names *names, void *arg);         /* for with_names (direct_ask.h): ARG is a struct opening */

/* The request under way */
extern unsigned run_gen;                        /* core_lock: its number; what has another one is over */
extern volatile int stop_run;               /* it ends within 250 ms (http.h).  By stop_set and stop_is */
/* How long the parts of an answer took, for the log.  The worker's; end 0: nobody waits.  For the month's numbers: last, when the user's last word was,
 * first, how long after it the first sound came (0 none yet), and late: the worker was busy when the request ended */
extern struct run_pace { long long end, heard, thought, last; long first; int late; } run_pace;
/* Before anything of an answer can be noticed (a tool, the first sound of the voice, the screen): 1 the request is over, 0 the talker went on and nothing comes of
 * the answer.  It may have been begun at a pause, while the microphone is still open (proto_direct.c).  The voice is asked before, so that the microphone is open
 * until there is something to play: run_paused, once the pause is as long as one that ends a request (a shorter one costs no voice), 0: the talker went on.
 * run_open: 1 while the request is not over */
int run_sure(void), run_paused(void), run_open(void);
void run_colour(unsigned run, int home);        /* the ring's colour while the Echo thinks and speaks: where speech goes */

/* After a save, with the new settings loaded (conf) */
void models_look(int fresh);                /* the services' lists of models, in the background: about once a day, or FRESH now */
void own_set(void);                         /* the Echo's own sentences in the language set now */
void zone_tell(void);                       /* the time zone goes to root's main.sh */
void wake_apply(void);                      /* the wake word that is set is listened for */

/* A reply of the run RUN was cut while it was said, by the wake word, the button or a "stop".  HEARD of it was, to the word; REST, to be freed, is what follows the
 * last whole sentence of that, which ends after HEARD's first KEPT bytes.  LISTEN: as for tell_end.  It is said when the cut turns out to have been for nothing
 * (proto_direct.c).  Called before the speaker is told that the reply is over, on the thread that says it */
void run_cut(unsigned run, const char *heard, size_t kept, char *rest, int listen);

void status_wake(struct buf *b);            /* for the status: the wake words there are, and which is set */
extern struct own_now { char hears[20]; int busy, tries; long long next; } own_now;        /* core_lock.  tries: the own sentences are not made yet */
#endif
