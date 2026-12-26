/* OpenAI's Realtime API for live.c, over a WebSocket (developers.openai.com, the realtime guides and reference, read 2026-12).
 *
 * Every message has a type.  The service finds the turns (server_vad) and starts and breaks off its answers itself; what
 * was really heard of one it has to be told (conversation.item.truncate), or it takes all of it for said.  After a tool's
 * answer it speaks only when asked to (response.create), and it refuses that while an answer is under way.  Not while the
 * user speaks either: that answer would talk into their sentence. */
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "live.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf: event's thread and the tools' */
static int answering, wanted, speaking;     /* an answer is under way; another is to be asked for, once that and the user are done; the user speaks */
static int ready;                           /* event's thread alone, and hello before it */
static char cut[100];                       /* the utterance talked over: what still comes of it is not played (event's thread alone) */

static void address(struct buf *path, const char *base, const char *model)
{
    size_t n = strlen(base); while (n && base[n - 1] == '/') n--;
    put(path, base, n); puts_(path, "/realtime?model=");
    for (; *model; model++) if (isalnum((unsigned char)*model) || strchr("-._", *model)) put(path, model, 1); else putf(path, "%%%02X", (unsigned char)*model);
}

static void hello(const char *model, const char *voice, const char *about, const char *tools)
{
    struct buf b = { 0 }; (void)model;
    pthread_mutex_lock(&lock); answering = wanted = speaking = 0; pthread_mutex_unlock(&lock); cut[0] = 0; ready = 0;
    puts_(&b, "{\"type\":\"session.update\",\"session\":{\"type\":\"realtime\",\"output_modalities\":[\"audio\"],\"audio\":{\"input\":{\"format\":{\"type\":\"audio/pcm\",\"rate\":24000},"
              "\"transcription\":{\"model\":\"gpt-transcribe\"},\"turn_detection\":{\"type\":\"server_vad\",\"create_response\":true,\"interrupt_response\":true}},"
              "\"output\":{\"format\":{\"type\":\"audio/pcm\",\"rate\":24000},\"voice\":"); put_json(&b, voice);
    puts_(&b, "}},\"instructions\":"); put_json(&b, about);
    puts_(&b, ",\"tool_choice\":\"auto\",\"tools\":["); puts_(&b, tools); puts_(&b, "]}}");
    live_send(&b);
}

static void audio(struct buf *b, const char *b64) { puts_(b, "{\"type\":\"input_audio_buffer.append\",\"audio\":\""); puts_(b, b64); puts_(b, "\"}"); }

/* Something changed: asks for the answer that is wanted, if it is time.  ID comes back in an error about it */
#define ASK "ask"
#define ASK_HELD "held"                     /* it had to wait until the user was done */
static void go_on(const char *id)
{
    struct buf b = { 0 };
    pthread_mutex_lock(&lock);
    int now = wanted && !answering && !speaking; if (now) { wanted = 0; answering = 1; }
    pthread_mutex_unlock(&lock);
    if (now) { putf(&b, "{\"type\":\"response.create\",\"event_id\":\"%s\"}", id); live_send(&b); }
}
static void answer(void) { pthread_mutex_lock(&lock); wanted = 1; pthread_mutex_unlock(&lock); go_on(ASK); }
static void speaks(int on)
{
    pthread_mutex_lock(&lock); speaking = on; pthread_mutex_unlock(&lock);
    if (!on) go_on(ASK_HELD);
}
/* It did not take a response.create, BUSY: because an answer is under way */
static void not_asked(const char *id, int busy)
{
    pthread_mutex_lock(&lock);
    if (!busy) answering = 0;
    /* its own answer to something said began in the same moment: after that one.  Unless what there is to tell was there
     * before the user was done: then that answer has it already */
    else if (strcmp(id, ASK_HELD)) wanted = 1;
    pthread_mutex_unlock(&lock);
}
static void text(const char *words)
{
    struct buf b = { 0 };
    puts_(&b, "{\"type\":\"conversation.item.create\",\"item\":{\"type\":\"message\",\"role\":\"user\",\"content\":[{\"type\":\"input_text\",\"text\":"); put_json(&b, words); puts_(&b, "}]}}");
    live_send(&b); answer();
}

static void talked_over(void)
{
    char item[100]; struct buf b = { 0 }; int ms = live_cut(item, sizeof item);
    if (ms < 0 || !item[0]) return;
    snprintf(cut, sizeof cut, "%s", item);
    puts_(&b, "{\"type\":\"conversation.item.truncate\",\"item_id\":"); put_json(&b, item); putf(&b, ",\"content_index\":0,\"audio_end_ms\":%d}", ms);
    live_send(&b);
}

/* ERR: {type, code, message}, as an HTTP error would have it */
static void fault(const struct json *j, int err)
{
    char type[64], code[64], message[400];
    json_str(j, json_get(j, err, "type"), type, sizeof type); json_str(j, json_get(j, err, "code"), code, sizeof code); json_str(j, json_get(j, err, "message"), message, sizeof message);
    live_failed(!strcmp(code, "invalid_api_key") ? 401 : strstr(code, "rate_limit") ? 429 : strstr(type, "server") ? 500 : 400, code, message);
}

/* An answer is over: said whole, broken off, failed, or it wants tools.  What a broken off one asked for is not done: its
 * arguments may be half there, and the user said something else since */
static void done(const struct json *j, int r)
{
    char id[100], name[80]; int calls = 0, whole = json_streq(j, json_get(j, r, "status"), "completed");
    pthread_mutex_lock(&lock); answering = 0; pthread_mutex_unlock(&lock);
    if (json_streq(j, json_get(j, r, "status"), "failed")) { fault(j, json_get(j, json_get(j, r, "status_details"), "error")); return; }
    if (whole) JSON_EACH(j, json_get(j, r, "output"), k) {
        int st = json_get(j, k, "status"); char *args;
        if (!json_streq(j, json_get(j, k, "type"), "function_call") || (st >= 0 && !json_streq(j, st, "completed"))) continue;
        if (!(args = live_string(j, json_get(j, k, "arguments")))) continue;
        json_str(j, json_get(j, k, "call_id"), id, sizeof id); json_str(j, json_get(j, k, "name"), name, sizeof name);
        live_tool(id, name, args); calls++;
        free(args);
    }
    if (calls) live_tools_go();
    go_on(ASK);
}

static void event(const struct json *j)
{
    char type[80], item[100], *s;
    json_str(j, json_get(j, 0, "type"), type, sizeof type);
    json_str(j, json_get(j, 0, "item_id"), item, sizeof item);
    if (!strcmp(type, "response.output_audio.delta")) {
        if (!strcmp(item, cut) || !(s = live_string(j, json_get(j, 0, "delta")))) return;
        live_voice(s, strlen(s), item);
        free(s);
    }
    else if (!strcmp(type, "session.updated")) { ready = 1; live_ready(); }
    else if (!strcmp(type, "input_audio_buffer.speech_started")) { talked_over(); speaks(1); live_talker(1, item); }
    else if (!strcmp(type, "input_audio_buffer.speech_stopped")) { live_talker(0, item); speaks(0); }
    else if (!strcmp(type, "conversation.item.input_audio_transcription.completed")) { if ((s = live_string(j, json_get(j, 0, "transcript"))) && *s) live_heard(s, item); free(s); }
    else if (!strcmp(type, "response.output_audio_transcript.done")) { if ((s = live_string(j, json_get(j, 0, "transcript")))) live_said(s, 1); free(s); }
    else if (!strcmp(type, "response.created")) { pthread_mutex_lock(&lock); answering = 1; pthread_mutex_unlock(&lock); }
    else if (!strcmp(type, "response.done")) done(j, json_get(j, 0, "response"));
    else if (!strcmp(type, "error")) {
        int e = json_get(j, 0, "error"); char code[64], id[20]; json_str(j, json_get(j, e, "code"), code, sizeof code); json_str(j, json_get(j, e, "event_id"), id, sizeof id);
        if (!ready) { fault(j, e); return; }     /* later ones are about one message, and the conversation goes on */
        int busy = !strcmp(code, "conversation_already_has_active_response");
        if (busy || !strcmp(id, ASK) || !strcmp(id, ASK_HELD)) not_asked(id, busy);
        if (!busy) fprintf(stderr, "direct: live: the service did not take a message (%s)\n", code);
    }
}

static void told(const struct live_told *t, int n)
{
    for (int i = 0; i < n; i++) {
        struct buf b = { 0 };
        puts_(&b, "{\"type\":\"conversation.item.create\",\"item\":{\"type\":\"function_call_output\",\"call_id\":"); put_json(&b, t[i].id);
        puts_(&b, ",\"output\":"); put_json(&b, t[i].result); puts_(&b, "}}");
        live_send(&b);
    }
    answer();
}

const struct live_service live_openai = { .id = "openai", .called = "openai,chat gpt,chatgpt,gpt", .model = "gpt-realtime-2.1", .voice = "marin", .voices = "alloy,ash,ballad,cedar,coral,echo,marin,sage,shimmer,verse", .models = "https://platform.openai.com/docs/models",
    .rate_in = 24000, .rate_out = 24000, .auth = "Authorization: Bearer %s", .tools = TOOLS_REALTIME, .address = address, .hello = hello, .audio = audio, .text = text, .event = event, .told = told };
