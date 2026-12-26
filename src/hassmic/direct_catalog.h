/* What services do not tell about themselves: which model is suggested for which job, and which voices there are.  From
 * catalog.json, built into the program, or a newer one from the project's repository.  Names only, and the only place that has them:
 * the code knows none */
#ifndef DIRECT_CATALOG_H
#define DIRECT_CATALOG_H
#include <stddef.h>
/* A job is "think", "live", "listen" or "speak": for each, a service has the "model" that is taken when nobody chose one, and where
 * there are any the "models" to suggest, the "voice" that is taken and the "voices" to choose from */
/* SERVICE's WHAT ("model", "voice") for JOB, "" none */
const char *catalog_name(const char *service, const char *job, const char *what, char *out, size_t cap);
struct buf;
void catalog_put(struct buf *b, const char *service, const char *job);      /* all it has for JOB, as JSON: {} or more */
void catalog_want(void);        /* looks for a newer one in the background, about once a day.  The clock has to be right */
#endif
