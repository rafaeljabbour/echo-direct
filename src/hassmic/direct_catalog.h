/* What services do not tell about themselves: where they are and how the settings page presents them, which model is suggested for which job, and
 * which voices there are.  From catalog.json, built into the program, and the names of models and voices from a newer one in the project's
 * repository.  It is the only place that has them: the code knows none.  A service that speaks as OpenAI did first is an entry there and no code
 * (docs/add-a-service.md) */
#ifndef DIRECT_CATALOG_H
#define DIRECT_CATALOG_H
#include <stddef.h>
/* A job is "think", "live", "listen" or "speak": for each, a service has the "model" that is taken when nobody chose one, and where
 * there are any the "models" to suggest, the "voice" that is taken and the "voices" to choose from */
/* SERVICE's WHAT ("model", "voice") for JOB; JOB NULL: what holds for all of it ("url", "effort").  "" none */
const char *catalog_name(const char *service, const char *job, const char *what, char *out, size_t cap);
/* The service whose address is BASE, which speaks API (NULL: either) and has JOB (NULL: any): its id there, "other" for all that it does not name */
const char *catalog_at(const char *api, const char *base, const char *job, char out[20]);
const char *catalog_url(const char *service, char *out, size_t cap);       /* where it is.  The tests have stand-ins: HASSMIC_<ID>, its id in capitals */
struct buf;
void catalog_put(struct buf *b);            /* all services, for the settings page, as they are in catalog.json */
void catalog_want(void);        /* looks for a newer one in the background, about once a day.  The clock has to be right */
#endif
