/* The models of a service, as it lists them itself (GET /models, which every service of direct mode has).  Which there are,
 * and which end when, is the service's to say: no name of a model is known here.  Read in the background only, now and
 * then; whoever asks gets what is known by now, which may be nothing */
#ifndef DIRECT_MODELS_H
#define DIRECT_MODELS_H
#include <stddef.h>

/* The list of the service at BASE is wanted: read now if it is older than a day, or FRESH: in any case.  AUTH, KEY as struct post's */
void models_want(const char *base, const char *auth, const char *key, int fresh);

struct model { char id[100], ends[11]; long long created; };      /* ends: "2027-02-26", "" nobody said so; created: 0 not told */
int  models_get(const char *base, struct model **out);          /* a copy, to be freed: how many, 0 none known */

int  model_ends(const char *base, const char *id, char out[11]);        /* its last day, "" none known.  1: that day has come */
/* The N-th best to take in the place of LIKE, itself among them, by its name and its age, of those that do not end soon if
 * there are others: 1, or 0: there are no more */
int  model_like(const char *base, const char *like, int n, char *out, size_t cap);
#endif
