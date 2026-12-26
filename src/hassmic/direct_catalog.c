#include "direct_catalog.h"
#include <pthread.h>
#include <string.h>
#include "direct_buf.h"
#include "json.h"

extern const char catalog_json[];           /* build/catalog.c */
static struct json all; static pthread_once_t once = PTHREAD_ONCE_INIT;
static void load(void) { if (json_parse(&all, catalog_json, strlen(catalog_json))) json_free(&all); }

static int job_of(const char *service, const char *job)
{
    pthread_once(&once, load);
    return all.t ? json_get(&all, json_get(&all, json_get(&all, 0, "services"), service), job) : -1;
}
const char *catalog_name(const char *service, const char *job, const char *what, char *out, size_t cap)
{
    int o = job_of(service, job); out[0] = 0;
    if (o >= 0) json_str(&all, json_get(&all, o, what), out, cap);
    return out;
}
void catalog_put(struct buf *b, const char *service, const char *job)
{
    int o = job_of(service, job);
    if (o >= 0) put(b, all.s + all.t[o].start, (size_t)(all.t[o].end - all.t[o].start)); else puts_(b, "{}");
}
