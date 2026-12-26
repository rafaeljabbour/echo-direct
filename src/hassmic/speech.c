#include "speech.h"
#include <string.h>
#include "direct_catalog.h"

extern const struct speech_way speech_http, speech_realtime, speech_gemini;
extern speech_hear speech_http_hear, speech_gemini_hear;
/* The last: the bytes of a text that a service says at once.  What limits it is mostly the sound's length, and there bytes are the better measure: a second is about
 * 15 of them in English and 13 in Chinese, Hindi's 36 only make the pieces shorter.  Counted with 12 a second, and read 2026-12 at
 * openai: a Realtime model ends after 4096 tokens or more, 20 a second (developers.openai.com/api/docs/guides/realtime-costs): 204 s;
 * gemini: 16384 tokens, 25 a second (ai.google.dev/gemini-api/docs/models/gemini-3.8-flash-lite-tts): 655 s;
 * other: 4096 characters at /audio/speech, as OpenAI has it.  One that takes less says so (proto_direct.c, say_piece) */
static const struct speech_service services[] = {
    { "openai", OPENAI, speech_http_hear, { "languages[]", "language" }, &speech_realtime, 2000 },
    { "gemini", GEMINI, speech_gemini_hear, { "languageCodes", NULL }, &speech_gemini, 6000 },
    { "other", NULL, speech_http_hear, { "language", "languages[]" }, &speech_http, 4000 },       /* the last: whatever has OpenAI's older audio API */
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
