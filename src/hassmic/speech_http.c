/* /audio/speech and /audio/transcriptions, as OpenAI had them first and many servers have them (Groq, local Whispers): the text goes and
 * the sound comes back, or the other way round */
#include "speech.h"

static int say(void *line, const struct speech_ask *a, const char *text, int (*data)(void *, const void *, size_t), void *arg, struct fault *f)
{
    static const char *const headers[] = { "Content-Type: application/json", NULL }; struct buf b = { 0 }, out = { 0 }; (void)line;
    puts_(&b, "{\"model\":"); put_json(&b, a->model);
    if (a->voice[0]) { puts_(&b, ",\"voice\":"); put_json(&b, a->voice); }
    puts_(&b, ",\"response_format\":\"pcm\",\"input\":"); put_json(&b, text); puts_(&b, "}");
    int rc = wire_post(&(struct post){ .base = a->base, .path = "/audio/speech", .auth = OPENAI_AUTH, .key = a->key, .headers = headers,
                                       .connect_s = a->connect_s, .low_s = a->silent_s, .stop = a->stop, .data = data, .arg = arg }, &b, &out, f);
    buf_free(&b); buf_free(&out);
    return rc;
}

const struct speech_way speech_http = { .id = "", .say = say };

int speech_http_hear(const struct hear_ask *a, char *text, size_t cap, struct fault *f)
{
    const char *const part[][2] = { { "model", a->model }, { "response_format", "json" }, { a->language_as, a->language } };
    return speech_form(a, "/audio/transcriptions", OPENAI_AUTH, part, sizeof part / sizeof *part, text, cap, f);
}
