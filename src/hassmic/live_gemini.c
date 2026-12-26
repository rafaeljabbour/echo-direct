/* Gemini Live for live.c: Google's BidiGenerateContent over a WebSocket (ai.google.dev/api/live, read 2026-12).
 *
 * After saferayar's client for hassmic (Gamer92000/echo-dot-assist#439, MIT), taken apart for live.c.
 *
 * Its messages have no type: each is an object with one or more of a few members, sent as binary frames.  The voice comes
 * faster than it plays; "interrupted" says that the user talks over it.  What was not heard Gemini reckons itself. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "live.h"

static char said[600];                      /* what it says in this turn, in pieces (event's thread alone) */
static void said_all(void) { if (said[0]) live_said(said); said[0] = 0; }

static void address(struct buf *path, const char *base, const char *model)
{
    (void)base; (void)model;                /* (the AI's own path is that of the OpenAI-style API, on the same host) */
    puts_(path, "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent");
}

static void hello(const char *model, const char *voice, const char *about, const char *tools)
{
    struct buf b = { 0 }; char name[120];
    said[0] = 0;
    snprintf(name, sizeof name, "%s%s", strncmp(model, "models/", 7) ? "models/" : "", model);
    puts_(&b, "{\"setup\":{\"model\":"); put_json(&b, name);
    puts_(&b, ",\"generationConfig\":{\"responseModalities\":[\"AUDIO\"]");
    if (voice[0]) { puts_(&b, ",\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":"); put_json(&b, voice); puts_(&b, "}}}"); }
    puts_(&b, "},\"systemInstruction\":{\"parts\":[{\"text\":"); put_json(&b, about);
    puts_(&b, "}]},\"tools\":[{\"functionDeclarations\":["); puts_(&b, tools);
    puts_(&b, "]}],\"inputAudioTranscription\":{},\"outputAudioTranscription\":{}}}");
    live_send(&b);
}

static void audio(struct buf *b, const char *b64)
{
    puts_(b, "{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\""); puts_(b, b64); puts_(b, "\"}}}");
}
static void text(const char *words)
{
    struct buf b = { 0 };
    puts_(&b, "{\"realtimeInput\":{\"text\":"); put_json(&b, words); puts_(&b, "}}");
    live_send(&b);
}

/* a string of J, unescaped (it may write "=" as \u003d), to be freed; NULL: none */
static char *string(const struct json *j, int t)
{
    if (json_type(j, t) != J_STR) return NULL;
    size_t cap = (size_t)(j->t[t].end - j->t[t].start) + 1; char *s = malloc(cap);
    if (s) json_str(j, t, s, cap);
    return s;
}

static void content(const struct json *j, int c)
{
    char words[400];
    if (json_bool(j, json_get(j, c, "interrupted"), 0)) { live_cut(NULL, 0); said_all(); }
    if (json_str(j, json_get(j, json_get(j, c, "inputTranscription"), "text"), words, sizeof words)) live_heard(words);
    JSON_EACH(j, json_get(j, json_get(j, c, "modelTurn"), "parts"), p) {
        char *d = string(j, json_get(j, json_get(j, p, "inlineData"), "data"));
        if (d) live_voice(d, strlen(d), "");
        free(d);
    }
    if (json_str(j, json_get(j, json_get(j, c, "outputTranscription"), "text"), words, sizeof words)) { size_t l = strlen(said); snprintf(said + l, sizeof said - l, "%s", words); }
    if (json_bool(j, json_get(j, c, "turnComplete"), 0)) said_all();
}

static void event(const struct json *j)
{
    char id[100], name[80], left[32]; int t;
    if (json_get(j, 0, "setupComplete") >= 0) live_ready();
    if ((t = json_get(j, 0, "serverContent")) >= 0) content(j, t);
    if ((t = json_get(j, json_get(j, 0, "toolCall"), "functionCalls")) >= 0) {
        JSON_EACH(j, t, k) {
            int a = json_get(j, k, "args"), n = a < 0 ? 0 : j->t[a].end - j->t[a].start; char *args = malloc((size_t)n + 1);
            json_str(j, json_get(j, k, "id"), id, sizeof id); json_str(j, json_get(j, k, "name"), name, sizeof name);
            if (args) { memcpy(args, a < 0 ? "" : j->s + j->t[a].start, (size_t)n); args[n] = 0; live_tool(id, name, args); }
            free(args);
        }
        live_tools_go();
    }
    JSON_EACH(j, json_get(j, json_get(j, 0, "toolCallCancellation"), "ids"), k) if (json_str(j, k, id, sizeof id)) live_untool(id);
    if ((t = json_get(j, 0, "goAway")) >= 0) { json_str(j, json_get(j, t, "timeLeft"), left, sizeof left); live_leaving(atoi(left)); }     /* "50s" */
    if ((t = json_get(j, 0, "error")) >= 0) { char m[400]; json_str(j, json_get(j, t, "message"), m, sizeof m); live_failed((int)json_int(j, json_get(j, t, "code"), 500), "", m); }
}

static void told(const struct live_told *t, int n)
{
    struct buf b = { 0 };
    puts_(&b, "{\"toolResponse\":{\"functionResponses\":[");
    for (int i = 0; i < n; i++) {
        puts_(&b, i ? ",{\"id\":" : "{\"id\":"); put_json(&b, t[i].id); puts_(&b, ",\"name\":"); put_json(&b, t[i].name);
        puts_(&b, ",\"response\":{\"result\":"); puts_(&b, t[i].result); puts_(&b, "}}");
    }
    puts_(&b, "]}}");
    live_send(&b);
}

const struct live_service live_gemini = { .id = "gemini", .called = "gemini", .model = "gemini-live-1", .voice = "", .rate_in = 16000, .rate_out = 24000,
    .auth = "x-goog-api-key: %s", .tools = TOOLS_GEMINI, .address = address, .hello = hello, .audio = audio, .text = text, .event = event, .told = told };
