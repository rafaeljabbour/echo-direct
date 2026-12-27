/* ElevenLabs, both ways (elevenlabs.io/docs/api-reference: text-to-speech/stream, speech-to-text/convert, voices/search, models/list and
 * eleven-api/resources/errors, read 2026-12-26, and tried with a key on an Echo Show 8 that day: the first sound of a sentence after 0.15 to 0.28 s).  The sound comes as it is made, as bare samples at the rate we play */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "speech.h"

#define AUTH "xi-api-key: %s"
#define HERE "/v1"                          /* the address ends so, but the voices are listed at /v2 */

static const char *const none[] = { NULL };
static const struct model_list voices = { .cut = HERE, .path = "/v2/voices?page_size=100", .auth = AUTH, .headers = none, .id = "voice_id" };
const struct model_list speech_elevenlabs_list = { .path = "/models", .auth = AUTH, .headers = none, .id = "model_id", .voices = &voices };

/* What it refused with, {"detail": {code, status, message}} (status: what the code was called before), as the other services would have said it */
static int refused(struct fault *f)
{
    static const struct { const char *in; int status; const char *about; } as[] = {
        { "voice", 400, "voice" }, { "model", 404, "model" }, { "credit", 402, "credit" }, { "quota", 402, "credit" }, { "too_long", 400, "too long" } };
    struct json j = { 0 }; char code[64], said[1000]; int d;
    if (f->status <= 0 || json_parse(&j, f->said, strlen(f->said)) || json_type(&j, d = json_get(&j, 0, "detail")) != J_OBJ) { json_free(&j); return -1; }
    if (!json_str(&j, json_get(&j, d, "code"), code, sizeof code) || !code[0]) json_str(&j, json_get(&j, d, "status"), code, sizeof code);
    json_str(&j, json_get(&j, d, "message"), said, sizeof said); json_free(&j);
    /* (a voice that the plan does not have: the code speaks of the plan alone) */
    const char *what = (f->status == 402 || f->status == 403) && strstr(said, "voice") ? "voice" : code; size_t i = 0, n = sizeof as / sizeof *as;
    while (i < n && !strstr(what, as[i].in)) i++;
    if (i < n) f->status = as[i].status;
    snprintf(f->said, sizeof f->said, "%s%s%s", i < n && !strstr(said, as[i].about) ? as[i].about : "", i < n && !strstr(said, as[i].about) ? ": " : "", said);
    snprintf(f->code, sizeof f->code, "%s", code);
    return -1;
}

/* It has no usual voice: the first of those that every account has */
static int any_voice(const struct speech_ask *a, char voice[64], struct fault *f)
{
    char base[256]; size_t n = strlen(a->base), c = strlen(HERE); struct buf out = { 0 }; struct json j = { 0 };
    snprintf(base, sizeof base, "%.*s", (int)(n >= c && !strcmp(a->base + n - c, HERE) ? n - c : n), a->base);
    if (wire_post(&(struct post){ .base = base, .path = "/v2/voices?page_size=1&voice_type=default", .auth = AUTH, .key = a->key, .headers = none,
                                  .connect_s = a->connect_s, .total_s = a->silent_s, .stop = a->stop }, NULL, &out, f)) { buf_free(&out); return refused(f); }
    voice[0] = 0;
    if (out.p && !json_parse(&j, out.p, out.n)) json_str(&j, json_get(&j, json_first(&j, json_get(&j, 0, "voices")), "voice_id"), voice, 64);
    json_free(&j); buf_free(&out);
    return voice[0] ? 0 : fault_is(f, FAULT_ODD, "it has no voice");
}
static int say(void *line, const struct speech_ask *a, const char *text, int (*data)(void *, const void *, size_t), void *arg, struct fault *f)
{
    static const char *const headers[] = { "Content-Type: application/json", NULL }; struct buf b = { 0 }, out = { 0 }; char voice[64], path[140]; (void)line;
    snprintf(voice, sizeof voice, "%s", a->voice);
    if (!voice[0] && any_voice(a, voice, f)) return -1;
    for (const char *c = voice; *c; c++) if (!isalnum((unsigned char)*c)) return fault_is(f, 400, "a voice is chosen by its ID there, of letters and digits");
    snprintf(path, sizeof path, "/text-to-speech/%s/stream?output_format=pcm_24000", voice);
    puts_(&b, "{\"model_id\":"); put_json(&b, a->model); puts_(&b, ",\"text\":"); put_json(&b, text); puts_(&b, "}");
    int rc = wire_post(&(struct post){ .base = a->base, .path = path, .auth = AUTH, .key = a->key, .headers = headers,
                                       .connect_s = a->connect_s, .low_s = a->silent_s, .stop = a->stop, .data = data, .arg = arg }, &b, &out, f);
    buf_free(&b); buf_free(&out);
    return rc ? refused(f) : 0;
}
const struct speech_way speech_elevenlabs = { .id = "elevenlabs", .say = say };

int speech_elevenlabs_hear(const struct hear_ask *a, char *text, size_t cap, struct fault *f)
{
    const char *const part[][2] = { { "model_id", a->model }, { "tag_audio_events", "false" }, { a->language_as, a->language } };       /* (else "(laughter)" would be among the words) */
    return speech_form(a, "/speech-to-text", AUTH, part, sizeof part / sizeof *part, text, cap, f) ? refused(f) : 0;
}
