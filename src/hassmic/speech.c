#include "speech.h"
#include <string.h>
#include "direct_catalog.h"

extern const struct speech_way speech_http, speech_realtime, speech_gemini, speech_elevenlabs;
extern speech_hear speech_http_hear, speech_gemini_hear, speech_elevenlabs_hear;
extern const struct model_list speech_elevenlabs_list;
/* most: the bytes of a text that a service says at once.  What limits it is mostly the sound's length, and there bytes are the better measure: a second is about
 * 15 of them in English and 13 in Chinese, Hindi's 36 only make the pieces shorter.  Counted with 12 a second, and read 2026-12 at
 * openai: a Realtime model ends after 4096 tokens or more, 20 a second (developers.openai.com/api/docs/guides/realtime-costs): 204 s;
 * gemini: 16384 tokens, 25 a second (ai.google.dev/gemini-api/docs/models/gemini-3.8-flash-lite-tts): 655 s;
 * elevenlabs: 5000 characters with its shortest model (elevenlabs.io/docs/overview/models);
 * other: 4096 characters at /audio/speech, as OpenAI has it.  One that takes less says so (direct_reply.c, say_piece)
 *
 * names: how it is told the names that may be said (direct_known.h), read 2026-12-27 at
 * openai: "keywords", no number given (developers.openai.com/api/docs/guides/speech-to-text); only gpt-transcribe has them, and an older model is asked without (direct_ask.c);
 * gemini: 1000 (ai.google.dev/gemini-api/docs/transcription, and api/generate-content for the name in generateContent);
 * elevenlabs: 1000, for a fifth to a quarter of the price more, and over 100 each request costs as 20 seconds do (elevenlabs.io/docs/api-reference/speech-to-text/convert);
 * mistral: as many as the model has room for beside the sound (docs.mistral.ai/studio/audio/speech-to-text/bias-context-and-vocabulary);
 * groq, together: Whisper has no list, but is told a text that came before, of 224 tokens (console.groq.com/docs/speech-to-text, docs.together.ai/docs/speech-to-text): 400 bytes.
 * Not a server that we do not know: what it makes of such a text, nobody can tell */
static const struct speech_service services[] = {
    { "openai", speech_http_hear, { "languages[]", "language" }, { "keywords[]", 100, 0 }, &speech_realtime, 2000, NULL },
    { "gemini", speech_gemini_hear, { "languageCodes", NULL }, { "customVocabulary", 100, 0 }, &speech_gemini, 6000, NULL },
    { "elevenlabs", speech_elevenlabs_hear, { "language_code", NULL }, { "keyterms", 100, 0 }, &speech_elevenlabs, 4000, &speech_elevenlabs_list },
    { "mistral", speech_http_hear, { "language", "languages[]" }, { "context_bias", 100, 0 }, &speech_http, 4000, NULL },
    { "groq", speech_http_hear, { "language", "languages[]" }, { "prompt", 100, 400 }, &speech_http, 4000, NULL },
    { "together", speech_http_hear, { "language", "languages[]" }, { "prompt", 100, 400 }, &speech_http, 4000, NULL },
    { NULL, speech_http_hear, { "language", "languages[]" }, { NULL, 0, 0 }, &speech_http, 4000, NULL },       /* the last: whatever has OpenAI's older audio API */
};

const struct speech_service *speech_at(const char *base)
{
    size_t i = 0; char id[20]; catalog_at(NULL, base, NULL, id);
    while (services[i].id && strcmp(services[i].id, id)) i++;
    return &services[i];
}

static void le(struct buf *b, uint32_t v, int bytes) { while (bytes--) { char c = (char)(v & 255); put(b, &c, 1); v >>= 8; } }
void speech_wav(struct buf *b, const struct hear_ask *a)
{
    uint32_t bytes = (uint32_t)a->n * 2, rate = (uint32_t)a->rate;
    puts_(b, "RIFF"); le(b, 36 + bytes, 4); puts_(b, "WAVEfmt "); le(b, 16, 4); le(b, 1, 2); le(b, 1, 2);
    le(b, rate, 4); le(b, rate * 2, 4); le(b, 2, 2); le(b, 16, 2); puts_(b, "data"); le(b, bytes, 4);
    put(b, a->pcm, bytes);
}

#define EDGE "hassmic7d1f0c52e9"
int speech_form(const struct hear_ask *a, const char *path, const char *auth, const char *const part[][2], size_t n, char *text, size_t cap, struct fault *f)
{
    static const char *const headers[] = { "Content-Type: multipart/form-data; boundary=" EDGE, NULL }; struct buf b = { 0 }, out = { 0 }; struct json j = { 0 }; int t;
    for (size_t i = 0; i < n; i++) if (part[i][0] && part[i][1][0]) {
        puts_(&b, "--" EDGE "\r\nContent-Disposition: form-data; name=\""); puts_(&b, part[i][0]); puts_(&b, "\"\r\n\r\n"); puts_(&b, part[i][1]); puts_(&b, "\r\n");
    }
    size_t line = 0; const size_t most = a->names ? a->names_as->bytes : 0;
    for (int i = 0; i < a->names; i++) {
        const size_t l = strlen(a->name[i]) + 2;
        if (most && line + l > most) continue;
        if (!line) { puts_(&b, "--" EDGE "\r\nContent-Disposition: form-data; name=\""); puts_(&b, a->names_as->as); puts_(&b, "\"\r\n\r\n"); } else puts_(&b, ", ");
        puts_(&b, a->name[i]); if (most) line += l; else puts_(&b, "\r\n");
    }
    if (line) puts_(&b, "\r\n");
    puts_(&b, "--" EDGE "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"request.wav\"\r\nContent-Type: audio/wav\r\n\r\n");
    speech_wav(&b, a); puts_(&b, "\r\n--" EDGE "--\r\n");
    int rc = wire_post(&(struct post){ .base = a->base, .path = path, .auth = auth, .key = a->key, .headers = headers,
                                       .connect_s = a->connect_s, .total_s = a->total_s, .stop = a->stop }, &b, &out, f);
    text[0] = 0;
    if (!rc && (!out.p || json_parse(&j, out.p, out.n) || (t = json_get(&j, 0, "text")) < 0)) rc = fault_is(f, FAULT_ODD, "an answer without text");
    else if (!rc) json_str(&j, t, text, cap);
    json_free(&j); buf_free(&b); buf_free(&out);
    return rc;
}
