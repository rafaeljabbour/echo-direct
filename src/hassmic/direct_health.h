/* What is known of each service of direct mode (direct_health.c): how it did last, what it took in the place of a name it did not have, what its
 * model does not take, which speech service is down, and the last trouble, for the settings page.
 * An entry is O, its token in this thread's settings (direct_conf.h), and what is known of it is found by all that a request to it depends on (id_of).
 * Two locks, both leaves: tried_lock for `tried` and the page's tests that wait, note_lock for all else.  `names_took` and `speaker` are each thread's own */
#ifndef DIRECT_HEALTH_H
#define DIRECT_HEALTH_H
#include <pthread.h>
#include <stdint.h>
#include <time.h>
#include "direct_buf.h"
#include "direct_conf.h"
#include "direct_fault.h"

/* In a question or in a test: what the settings page says of it.  A result is found by all that the request depended on (ID),
 * so after a change of the key, the model or the address there is none.  Known after a restart too, but for the service's
 * own words: state/direct-tried has a line for each, "<id> <trouble> <model> <voice>".  The last two, "-" for none, are what the
 * service took in the place of a name it did not have (with_names) */
#define UNNAMED "."                         /* no voice at all, which leaves it to the service */
typedef uint8_t use_id[16];
struct names { char model[100], voice[64]; };
extern struct tried { use_id id; enum trouble what; long ms; char said[240]; struct names instead; enum trouble told; } tried[USES];        /* tried_lock; the oldest first.  told: the user was told of it (ai_untold) */
extern pthread_mutex_t tried_lock;
void use_id_of(struct use u, use_id id);        /* of all that a request to U depends on */
int  id_in(use_id *list, int n, const use_id id);       /* its place in LIST, -1 */
int  tried_at(const use_id id);             /* its place in `tried`, -1; tried_lock held */
extern __thread struct names names_took;          /* what this thread's last request was done with, where that was not what the settings say: with_names sets it */
void did_go(struct use u, enum trouble t, long ms);     /* U's request ended with T, after MS (0: a question, whose time says little).  `fault_said` has the service's words */

/* The last trouble, until something works again: what the settings page shows */
extern struct trouble_note { enum trouble what; char who[80], said[240]; time_t at; } health_note;        /* note_lock */
extern pthread_mutex_t note_lock;
void health_noted(enum trouble what, const char *who);        /* WHO, as the page names it, ended with WHAT; `fault_said` has its words */

int  health_tidy(int route, int is);               /* an AI at a server that may leave its thoughts in the text: 1 when it is known not to.  IS: seen now, -1: nothing new */

/* Listening and speaking each have a service and may have a second one, which stands in when the first fails */
int  speech_wish(void);                     /* which the user asked for: 1 home, 0 cloud, -1 as saved */
int  speech_wish_keep(const char *where);   /* "home", "cloud" or "saved" from now on (state/speech).  0, or -1: not written */
int  choice_of(int part, int *then);        /* PART's services as the user wants them: the first's token, the other's in *THEN (-1 none) */
int  service_of(int part, int *then);       /* the same in the order to try them: one that failed comes second */
int  is_down(int part, int o);
int  health_mark(int part, int o, int well, int s);        /* O's service answers (WELL) or is down for S seconds at least.  1: it was otherwise until now */
int  health_rests(int part, int o);                /* it is down, and not to be tried yet */
void health_went(int part, int o, enum trouble t); /* how O's service did */
/* An AI that gives no answer has the others stand in */
int  ai_now(int first);                     /* whom to ask what is for FIRST: that one, or another while it rests */
int  ai_else(int first, int after);         /* the next that may answer in its place, behind AFTER in the settings (-1: from the first on).  -1: none */
enum trouble ai_untold(int o, int told);    /* why O gave no answer, where the user was not told of that yet, T_NONE else.  TOLD: now they are */
int  speech_choice(const char *where, char *out, size_t cap);   /* the tool speech_service (tool_hooks): what is used now, after a change to WHERE when given */

/* What a model and a voice are called: the settings' names, else the catalog's suggestion */
struct names names_suggested(int part, int o), names_set(int part, int o), names_like(int part, int o);     /* the catalog's; what is set; what another model is to be like */
struct names names_now(int part, int o);    /* what O's service is asked for now: what it took the last time in the place of a name it did not have */
extern const int part_does[];                    /* by part: what a model must do to stand in (direct_models.h) */
void model_lasting(const char *base, const char *like, int part, char model[100]);       /* MODEL, or another like LIKE when its last day has come */
extern __thread int speaker;                /* the route of the AI that answers on this thread; 0: the Echo speaks for itself */
#define VOICES_GONE 8
extern struct voice_gone { char at[256], voice[64]; } voice_gone[VOICES_GONE];     /* note_lock: an AI's own voice that the service at AT refused */
int  own_voice(int o, char voice[64]);      /* into VOICE the one that `speaker` has of its own at O's service: 1, or 0 and VOICE stays */
void voice_went(int o, const char *voice);
void names_forget(int part, int o);         /* a test asks for what is set, whatever was refused before */
#endif
