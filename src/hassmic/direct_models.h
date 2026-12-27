/* The models of a service, and its voices, as it lists them itself.  Which there are, and which end when, is the
 * service's to say: no name of a model is known here.  Read in the background only, now and then; whoever asks gets what is
 * known by now, which may be nothing */
#ifndef DIRECT_MODELS_H
#define DIRECT_MODELS_H
#include "direct_buf.h"

/* Where a service has its list (ai.c, speech.c).  cut: what its address ends with that the list's does not, NULL nothing.  before: what stands before each name in the list, NULL nothing.  auth, headers as struct post's.
 * id: what it calls a name, NULL "id" or "name".  voices: where it lists those, NULL nowhere */
struct model_list { const char *cut, *path, *before, *auth, *const *headers, *id; const struct model_list *voices; };
/* The list of the service at BASE is wanted: read now if it is older than a day, or FRESH: in any case */
void models_want(const char *base, const struct model_list *l, const char *key, int fresh);
/* until the list that is being read for BASE is there or could not be read, at most MS, and only while *STOP is 0 */
void models_wait(const char *base, int ms, const volatile int *stop);
void models_put(struct buf *b, const char *base);      /* for the settings page: {reading, models: [{id, title, ends, created, does}], voices: [{id, title}]}, voices only where it lists some.  title, ends, created and does only where the service says so */

enum { DOES_THINK = 1, DOES_LIVE = 2, DOES_OTHER = 4, DOES_LISTEN = 8, DOES_SPEAK = 16 };
/* title: what people call it, "" none; ends: "2027-02-26", "" nobody said so; stays: it goes on after that day while it is listed;
 * created: 0 not told; does: which of these, 0 not told */
struct model { char id[100], title[80], ends[11], stays, does; long long created; };
int  models_get(const char *base, struct model **out);          /* a copy, to be freed: how many, 0 none known */

int  model_ends(const char *base, const char *id, char out[11]);        /* its last day, "" none known.  1: that day has come */
/* The N-th best to take in the place of LIKE, itself among them, by its name and its age, of those that do not end soon if
 * there are others: 1, or 0: there are no more.  DOES: what it is for, 0 its name says it.  To think, only one of the same kind,
 * called the same but for the version: another word may stand for a dearer one, or for one that makes pictures */
int  model_like(const char *base, const char *like, int does, int n, char *out, size_t cap);
#endif
