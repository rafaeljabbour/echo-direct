#include "speech.h"
#include <string.h>
#include "direct_catalog.h"

extern const struct speech_way speech_http, speech_realtime, speech_gemini;
extern speech_hear speech_http_hear, speech_gemini_hear;
static const struct speech_service services[] = {
    { "openai", OPENAI, speech_http_hear, { "languages[]", "language" }, &speech_realtime },
    { "gemini", GEMINI, speech_gemini_hear, { "languageCodes", NULL }, &speech_gemini },
    { "other", NULL, speech_http_hear, { "language", "languages[]" }, &speech_http },       /* the last: whatever has OpenAI's older audio API */
};
#define SERVICES (sizeof services / sizeof *services)

const struct speech_service *speech_at(const char *base)
{
    size_t i = 0; base = wire_known(base);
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

static void le(struct buf *b, uint32_t v, int bytes) { while (bytes--) { char c = (char)(v & 255); put(b, &c, 1); v >>= 8; } }
void speech_wav(struct buf *b, const struct hear_ask *a)
{
    uint32_t bytes = (uint32_t)a->n * 2, rate = (uint32_t)a->rate;
    puts_(b, "RIFF"); le(b, 36 + bytes, 4); puts_(b, "WAVEfmt "); le(b, 16, 4); le(b, 1, 2); le(b, 1, 2);
    le(b, rate, 4); le(b, rate * 2, 4); le(b, 2, 2); le(b, 16, 2); puts_(b, "data"); le(b, bytes, 4);
    put(b, a->pcm, bytes);
}
