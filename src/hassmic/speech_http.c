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

#define EDGE "hassmic7d1f0c52e9"
int speech_http_hear(const struct hear_ask *a, char *text, size_t cap, struct fault *f)
{
    static const char *const headers[] = { "Content-Type: multipart/form-data; boundary=" EDGE, NULL };
    const char *const part[][2] = { { "model", a->model }, { "response_format", "json" }, { a->language_as, a->language_as ? a->language : "" } };
    struct buf b = { 0 }, out = { 0 }; struct json j = { 0 };
    for (size_t i = 0; i < sizeof part / sizeof *part; i++) if (part[i][1][0]) {
        puts_(&b, "--" EDGE "\r\nContent-Disposition: form-data; name=\""); puts_(&b, part[i][0]); puts_(&b, "\"\r\n\r\n"); puts_(&b, part[i][1]); puts_(&b, "\r\n");
    }
    puts_(&b, "--" EDGE "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"request.wav\"\r\nContent-Type: audio/wav\r\n\r\n");
    speech_wav(&b, a); puts_(&b, "\r\n--" EDGE "--\r\n");
    int rc = wire_post(&(struct post){ .base = a->base, .path = "/audio/transcriptions", .auth = OPENAI_AUTH, .key = a->key, .headers = headers,
                                       .connect_s = a->connect_s, .total_s = a->total_s, .stop = a->stop }, &b, &out, f), t;
    text[0] = 0;
    if (!rc && (!out.p || json_parse(&j, out.p, out.n) || (t = json_get(&j, 0, "text")) < 0)) rc = fault_is(f, FAULT_ODD, "an answer without text");
    else if (!rc) json_str(&j, t, text, cap);
    json_free(&j); buf_free(&b); buf_free(&out);
    return rc;
}
