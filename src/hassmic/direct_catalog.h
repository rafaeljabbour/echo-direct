/* What services do not tell about themselves: which model is suggested for which job, and which voices there are.  From
 * catalog.json, built into the program.  Names only, and the only place that has them: the code knows none */
#ifndef DIRECT_CATALOG_H
#define DIRECT_CATALOG_H
#include <stddef.h>
/* SERVICE's WHAT ("model", "voice") for JOB ("listen", "speak"), "" none */
const char *catalog_name(const char *service, const char *job, const char *what, char *out, size_t cap);
struct buf;
void catalog_put(struct buf *b, const char *service, const char *job);      /* all it has for JOB, as JSON: {} or more */
#endif
