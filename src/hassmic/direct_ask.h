/* One question (direct_ask.c): sound to words, words to an answer, an answer to sound, each with its second try and
 * with another model or voice where a service does not have the one that is set.  It keeps nothing of a question but in
 * the thread that asks: the worker sets question_end, stopper and hurry for a question, a test or the background for a
 * request of its own (with `fault_said`, `names_took` and `speaker`: direct_fault.h, direct_health.h) */
#ifndef DIRECT_ASK_H
#define DIRECT_ASK_H
#include <stddef.h>
#include <stdint.h>
#include "direct_buf.h"
#include "direct_conf.h"
#include "direct_fault.h"
#include "direct_health.h"
#include "direct_tools.h"

#define MIC_RATE 16000                          /* of the microphone's sound */

#define QUESTION_S 180                      /* the longest a question takes, from the end of its words to its answer's: a slow computer at home may need minutes */

extern __thread long long question_end;     /* the worker's question must be answered by then (limit_now's clock); 0: none runs, a request has its own time */
extern __thread const volatile int *stopper;        /* ends this thread's request: the run's stop flag, until the thread sets one of its own */
extern __thread int ask_hurry;                  /* another service stands by: this one gets two seconds to pick up.  Over once a tool was used: nobody begins anew then */

/* Some take no tools, not those of the connected services, or tools only without reasoning, and refuse the whole request.
 * It is asked again without, and what then worked is known for a while: they learn, and get new settings */
enum { NO_EFFORT = 1, NO_HANDS = 2, NO_TOOLS = 4, NO_LANGUAGE = 8, NO_ALONG = 16, NO_NAMES = 32 };     /* the last three: the language as the service's other models want it (speech.h); its answer comes at once; the names that may be said */

int  spared(struct use u);                  /* what U is not given now */
void spare_it(struct use u, int no);        /* U answered without NO */

/* ONE with O's names.  Where its service does not have the model or the voice, with another */
enum trouble with_names(int part, int o, enum trouble (*one)(int o, const struct names *n, void *arg), void *arg);

extern const char ask_prompt[], ask_always[];       /* what an AI is told when the user wrote nothing, and what every AI is told */
void told_first(struct buf *b);             /* what every AI is told before a question: what always holds, how to talk, what it was asked to remember */
void told_now(struct buf *b);               /* and behind all else: the time, the place, the room */
struct telling;
/* ROUTE's answer to Q: to be freed, or NULL.  WHO: whose tools it has, 0 none.  EARLIER: the last turns are sent along.  ABOUT: its instructions,
 * NULL what every AI is told.  NOW: how the speaker is as Q is asked (tools_now), NULL nothing.  DID: what it did for it.  TRY_: only to see whether it answers: no tool is run.  MOST:
 * only to see how much it reads, so many tokens of an answer are enough.  read: the tokens it says it was sent, 0 unknown.
 * live: its answer is a live conversation instead, and answer is "" (direct_call.h).
 * unproven: it answers in the place of an AI that was sure to be the right one, and is not itself: its tools are open as after text from outside.
 * TELL: it is said while it is written, as far as that is possible; the answer is there in the end all the same */
struct question { const char *q, *now; enum tool_user who; int earlier; const char *about; struct buf *did; int try_, most, unproven; struct telling *tell; struct goes_live live; char *answer; long long read; };

enum trouble ask_think_as(int route, const struct names *names, void *arg);        /* for with_names: ARG is a struct question */
char *ask_think(int route, int unproven, const char *q, enum tool_user who, struct buf *did, struct telling *tell, struct goes_live *live, enum trouble *why);      /* ROUTE's answer to the user's Q, with its tools: to be freed, or NULL and *WHY.  *LIVE: as in a question; NULL: it has no tool for that */

/* The same from the first AI that has one: *ROUTE is who is asked, and then who answered, or whose failure *WHY is.  Another one is asked only while nothing was done and nothing said.
 * ONLY: nobody else, as the user named that one.  SURE: it is for one that proves who it is (is_proven), so one that does not has its tools open only as after text from outside: whoever
 * cuts off the cloud could else pose as the one at home that answers then */
char *ask_any(int *route, int only, int sure, const char *q, enum tool_user who, struct buf *did, struct telling *tell, struct goes_live *live, enum trouble *why);

enum trouble transcribe(int o, const int16_t *pcm, size_t n, char *text, size_t cap);      /* what O's service hears in N samples */
enum trouble ask_hear(const int16_t *pcm, size_t n, char *text, size_t cap, int *used);        /* the request's words from the first service that has them; *USED the one that did */
extern long long home_ms;                   /* what the one at home needed last.  The worker's */
extern __thread struct hear_took { long ms; char by[20]; } hear_took;      /* this thread's last words: how long they took from the recording to its text, and whose service gave them */
const char *speech_name(int o, char out[20]);        /* the service of an entry for listening or speaking, as the month's numbers name it: no address */

enum trouble ask_voice(int o, const char *text, int (*data)(void *, const void *, size_t), void *arg);      /* TEXT in O's voice, as sound to DATA */
void early_open(void);                      /* the voice's connection is opened for the answer while the AI thinks.  The worker's */
void early_drop(void);
#endif
