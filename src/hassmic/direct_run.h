/* The run (proto_direct.c) for the files that work in its name: the settings page (direct_page.c), whose save sets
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
void run_colour(unsigned run, int home);        /* the ring's colour while the Echo thinks and speaks: where speech goes */

/* After a save, with the new settings loaded (conf) */
void models_look(int fresh);                /* the services' lists of models, in the background: about once a day, or FRESH now */
void own_set(void);                         /* the Echo's own sentences in the language set now */
void zone_tell(void);                       /* the time zone goes to root's main.sh */
void wake_apply(void);                      /* the wake word that is set is listened for */

void status_wake(struct buf *b);            /* for the status: the wake words there are, and which is set */
extern struct own_now { char hears[20]; int busy, tries; long long next; } own_now;        /* core_lock.  tries: the own sentences are not made yet */
#endif
