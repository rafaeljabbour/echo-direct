/* Gemini's own generateContent for sound, both ways (ai.google.dev/gemini-api/docs/speech-generation, tried 2026-12-26: its
 * OpenAI-style address has neither).  The voice comes as server-sent events, each with a piece of sound in base64; a text is read
 * word for word as it is, without being told to */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hash.h"
#include "speech.h"

#define EVENT_MAX (8 * 1024 * 1024)         /* one event: two minutes of sound */
static const char *const headers[] = { "Content-Type: application/json", NULL };

/* The address of its own API, and MODEL's METHOD there */
static void place(const char *at, const char *model, const char *method, char base[256], char path[200])
{
    size_t n = strlen(at), c = strlen(GEMINI_CUT);
    snprintf(base, 256, "%.*s", (int)(n >= c && !strcmp(at + n - c, GEMINI_CUT) ? n - c : n), at);
    snprintf(path, 200, "/%s%s:%s", strncmp(model, "models/", 7) ? "models/" : "", model, method);
}
/* Why it gave nothing, "" where it does not say */
static void ended(const struct json *j, int c, char why[64])
{
    int feedback = json_get(j, 0, "promptFeedback");
    if (json_get(j, c, "finishReason") >= 0) json_str(j, json_get(j, c, "finishReason"), why, 64);
    else if (json_get(j, feedback, "blockReason") >= 0) json_str(j, json_get(j, feedback, "blockReason"), why, 64);
}

/* ---------------------------------------------------------------- text to sound */

struct stream { struct buf line; int any, bad, rc; char why[64]; int (*data)(void *, const void *, size_t); void *arg; struct fault *f; };

static int sound(struct stream *s, const char *b64)
{
    size_t n = strlen(b64), cap = n / 4 * 3 + 4; char *raw = malloc(cap); long got = raw ? b64_decode(b64, n, (uint8_t *)raw, cap) : -1;
    if (got < 0) s->rc = fault_is(s->f, FAULT_ODD, "it sent sound that is broken");
    for (long i = 0; i < got && !s->rc; i += SPEECH_PIECE) {
        s->any = 1;
        if (s->data(s->arg, raw + i, (size_t)(got - i < SPEECH_PIECE ? got - i : SPEECH_PIECE))) s->rc = fault_is(s->f, FAULT_CUT, "");
    }
    free(raw);
    return s->rc;
}
static int event(struct stream *s, const char *text, size_t n)
{
    struct json j = { 0 };
    if (json_parse(&j, text, n)) s->rc = fault_is(s->f, FAULT_ODD, "an answer that is no JSON");
    else if (json_get(&j, 0, "error") >= 0) {                  /* (in the middle of it, with 200 long gone) */
        long long code = json_int(&j, json_get(&j, json_get(&j, 0, "error"), "code"), 0);
        s->rc = fault_is(s->f, code >= 400 && code < 600 ? (int)code : 500, ""); snprintf(s->f->said, sizeof s->f->said, "%.*s", (int)n, text);
    } else {
        int c = json_first(&j, json_get(&j, 0, "candidates")); ended(&j, c, s->why);
        JSON_EACH(&j, json_get(&j, json_get(&j, c, "content"), "parts"), p) {
            char *d = s->rc ? NULL : wire_string(&j, json_get(&j, json_get(&j, p, "inlineData"), "data"));
            if (d) sound(s, d);
            free(d);
        }
    }
    json_free(&j);
    return s->rc;
}
static int more(void *arg, const void *d, size_t n)
{
    struct stream *s = arg; const char *p = d, *e;
    for (; (e = memchr(p, '\n', n)); n -= (size_t)(e + 1 - p), p = e + 1) {
        put(&s->line, p, (size_t)(e - p));
        int rc = !s->line.bad && s->line.n > 5 && !memcmp(s->line.p, "data:", 5) ? event(s, s->line.p + 5, s->line.n - 5) : 0;
        s->line.n = 0;
        if (rc) return 1;
    }
    put(&s->line, p, n);
    if (s->line.bad || s->line.n > EVENT_MAX) { s->rc = fault_is(s->f, FAULT_ODD, "far too much at once"); return 1; }
    return 0;
}
static int say(void *line, const struct speech_ask *a, const char *text, int (*data)(void *, const void *, size_t), void *arg, struct fault *f)
{
    struct buf b = { 0 }, out = { 0 }; struct fault why = { 0 }; struct stream s = { .data = data, .arg = arg, .f = &why }; char base[256], path[200]; (void)line;
    place(a->base, a->model, "streamGenerateContent?alt=sse", base, path);
    puts_(&b, "{\"contents\":[{\"role\":\"user\",\"parts\":[{\"text\":"); put_json(&b, text);
    puts_(&b, "}]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"]");
    if (a->voice[0]) { puts_(&b, ",\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":"); put_json(&b, a->voice); puts_(&b, "}}}"); }
    puts_(&b, "}}");
    int rc = wire_post(&(struct post){ .base = base, .path = path, .auth = GEMINI_AUTH, .key = a->key, .headers = headers,
                                       .connect_s = a->connect_s, .low_s = a->silent_s, .stop = a->stop, .data = more, .arg = &s }, &b, &out, f);
    if (s.rc) { *f = why; mask_key(f->said, strlen(f->said), a->key); rc = -1; }
    else if (!rc && !s.any) {
        char no[120]; snprintf(no, sizeof no, "it said nothing%s%s", s.why[0] ? ": " : "", s.why);
        rc = fault_is(f, s.why[0] && strcmp(s.why, "STOP") ? 400 : 500, no);
    }
    buf_free(&b); buf_free(&out); buf_free(&s.line);
    return rc;
}
const struct speech_way speech_gemini = { .id = "gemini", .say = say };

/* ---------------------------------------------------------------- sound to text */

int speech_gemini_hear(const struct hear_ask *a, char *text, size_t cap, struct fault *f)
{
    struct buf wav = { 0 }, b = { 0 }, out = { 0 }, words = { 0 }; struct json j = { 0 }; char base[256], path[200], why[64] = "";
    place(a->base, a->model, "generateContent", base, path); text[0] = 0;
    speech_wav(&wav, a); char *b64 = wav.bad ? NULL : malloc(4 * (wav.n / 3 + 1) + 1);
    if (!b64) { buf_free(&wav); return fault_is(f, 503, "no memory"); }
    b64_encode(wav.p, wav.n, b64, 0, 1); buf_free(&wav);
    puts_(&b, "{\"contents\":[{\"role\":\"user\",\"parts\":[{\"inlineData\":{\"mimeType\":\"audio/wav\",\"data\":\""); puts_(&b, b64); puts_(&b, "\"}}]}]"); free(b64);
    if (a->language[0] && a->language_as) {
        puts_(&b, ",\"generationConfig\":{\"audioTranscriptionConfig\":{"); put_json(&b, a->language_as); puts_(&b, ":["); put_json(&b, a->language); puts_(&b, "]}}");
    }
    puts_(&b, "}");
    int rc = wire_post(&(struct post){ .base = base, .path = path, .auth = GEMINI_AUTH, .key = a->key, .headers = headers,
                                       .connect_s = a->connect_s, .total_s = a->total_s, .stop = a->stop }, &b, &out, f), c;
    if (!rc && (!out.p || json_parse(&j, out.p, out.n))) rc = fault_is(f, FAULT_ODD, "an answer that is no JSON");
    else if (!rc) {                         /* (nobody spoke: no text, or not even a part) */
        c = json_first(&j, json_get(&j, 0, "candidates")); ended(&j, c, why);
        JSON_EACH(&j, json_get(&j, json_get(&j, c, "content"), "parts"), p) { char *t = wire_string(&j, json_get(&j, p, "text")); if (t) puts_(&words, t); free(t); }
        if (words.n) {
            size_t n = words.n < cap ? words.n : cap - 1;
            while (n < words.n && n && ((unsigned char)words.p[n] & 0xc0) == 0x80) n--;      /* a whole character */
            memcpy(text, words.p, n); text[n] = 0;
        }
        else if (why[0] && strcmp(why, "STOP")) { char no[120]; snprintf(no, sizeof no, "it did not write down what was said: %s", why); rc = fault_is(f, 400, no); }
        else if (c < 0) rc = fault_is(f, FAULT_ODD, "an answer without text");
    }
    json_free(&j); buf_free(&b); buf_free(&out); buf_free(&words);
    return rc;
}
