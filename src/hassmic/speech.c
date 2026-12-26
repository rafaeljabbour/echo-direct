#include "speech.h"
#include <stdlib.h>
#include <string.h>
#include "direct_catalog.h"

#define OPENAI "https://api.openai.com/v1"

extern const struct speech_way speech_http, speech_realtime;
static const struct speech_service services[] = {
    { "openai", OPENAI, OPENAI_AUTH, "languages[]", &speech_realtime },
    { "other", NULL, OPENAI_AUTH, "language", &speech_http },       /* the last: whatever has OpenAI's older audio API */
};
#define SERVICES (sizeof services / sizeof *services)

const char *openai_url(void) { const char *e = getenv("HASSMIC_OPENAI"); return e ? e : OPENAI; }       /* (the tests have a stand-in) */
const struct speech_service *speech_at(const char *base)
{
    size_t i = 0;
    if (!strcmp(base, openai_url())) base = OPENAI;
    while (i < SERVICES - 1 && strcmp(services[i].base, base)) i++;
    return &services[i];
}
void speech_services(struct buf *b)
{
    for (size_t i = 0; i < SERVICES; i++) {
        puts_(b, i ? ",{\"goes_to\":" : "[{\"goes_to\":"); put_json(b, services[i].base ? services[i].base : "");
        puts_(b, ",\"listen\":"); catalog_put(b, services[i].id, "listen"); puts_(b, ",\"speak\":"); catalog_put(b, services[i].id, "speak"); puts_(b, "}");
    }
    puts_(b, "]");
}
