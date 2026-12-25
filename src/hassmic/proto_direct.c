/* Direct mode (-P direct): the Echo answers by itself, with no Home Assistant and no PC.  A request's audio goes to a
 * speech-to-text service, the words to the AI their first word names ("smart ..."), its answer to a
 * text-to-speech service, and the speech to the speaker.  Everything about it is in state/direct.json, which the
 * settings page writes (direct_save, web.c /api/direct) and which is read anew for each request (docs/direct.md).
 *
 * Threads: main.c calls start, audio, end, stop and cancel with core_lock held, so none of them may wait for a server.
 * They leave a job for the one worker thread here, which holds the lock only to look at or change the run.  `gen`
 * counts runs: a worker whose run was given up meanwhile finds another number and drops what it has. */
#include <errno.h>
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "clock.h"
#include "core.h"
#include "direct.h"
#include "http.h"
#include "json.h"
#include "logread.h"
#include "sntp.h"
#include "statefile.h"

#define RATE 16000
#define TTS_RATE 24000                      /* what OpenAI's "pcm" speech format is: 16 bit, mono */
#define REQUEST_S 15                        /* the longest request */
#define SILENCE_S 6                         /* nobody spoken by then: the turn ends, and nothing is uploaded */
#define HEARD_MIN 30                        /* 10 ms frames of the talker that make a request (as micend.c's) */
#define ANSWER_MAX (1024 * 1024)
#define SAY_MAX 3000                        /* bytes of an answer that are spoken */
#define TURNS 6                             /* earlier questions and answers sent along */
#define FORGET_S 300

/* ---------------------------------------------------------------- text that grows */

struct buf { char *p; size_t n, cap; int bad; };

static void put(struct buf *b, const void *d, size_t n)
{
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = (b->n + n + 1) * 2; char *p = realloc(b->p, c);
        if (!p) { b->bad = 1; return; }
        b->p = p; b->cap = c;
    }
    memcpy(b->p + b->n, d, n); b->n += n; b->p[b->n] = 0;
}
static void puts_(struct buf *b, const char *s) { put(b, s, strlen(s)); }
static void put_json(struct buf *b, const char *s)      /* as a JSON string, quotes included */
{
    size_t cap = strlen(s) * 6 + 3; char *t = malloc(cap);
    if (!t || json_esc(t, cap, s) < 0) b->bad = 1; else puts_(b, t);
    free(t);
}
static void buf_free(struct buf *b) { free(b->p); memset(b, 0, sizeof *b); }

/* ---------------------------------------------------------------- the run (core_lock held) */

enum { JOB_NONE, JOB_ANSWER, JOB_SILENCE };
static pthread_cond_t wake_worker = PTHREAD_COND_INITIALIZER;
static int job;
static unsigned gen;
static volatile int stop_run;               /* the worker's request under way ends within 250 ms (http.h) */
static int16_t *mic; static size_t mic_n;   /* the request so far, REQUEST_S at most */
static int mic_open;

static void drop(void) { gen++; job = JOB_NONE; mic_open = 0; stop_run = 1; }
static void submit(int what) { mic_open = 0; job = what; pthread_cond_signal(&wake_worker); }

static void start(void) { drop(); mic_n = 0; mic_open = 1; }
static void audio(const void *pcm, size_t len)
{
    size_t n = len / 2, room = (size_t)REQUEST_S * RATE - mic_n;
    if (!mic_open || !mic) return;
    if (n > room) n = room;
    memcpy(mic + mic_n, pcm, n * 2); mic_n += n;
    if (mic_n >= (size_t)SILENCE_S * RATE && core_talker_heard() < HEARD_MIN) submit(JOB_SILENCE);
    else if (mic_n >= (size_t)REQUEST_S * RATE) submit(JOB_ANSWER);
}
static void end(void) { if (mic_open) submit(JOB_ANSWER); }

/* ---------------------------------------------------------------- state/direct.json */

/* As read last by this thread: the worker's, or a request's to the settings page or its test, which free it (conf_free) */
static __thread struct json conf; static __thread char *conf_text;

static void state_path(char *out, size_t cap, const char *file)
{
    const char *d = getenv("HASSMIC_STATE");
    snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", file);
}
static void conf_free(void) { json_free(&conf); memset(&conf, 0, sizeof conf); free(conf_text); conf_text = NULL; }
static int conf_load(void)
{
    char p[300]; long n;
    state_path(p, sizeof p, "direct.json");
    conf_free();
    FILE *f = fopen(p, "rb");
    if (!f) { fprintf(stderr, "direct: no %s: %s\n", p, strerror(errno)); return -1; }
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n < 65536 && !fseek(f, 0, SEEK_SET) && (conf_text = malloc((size_t)n + 1))) {
        size_t got = fread(conf_text, 1, (size_t)n, f); conf_text[got] = 0;
        if (!json_parse(&conf, conf_text, got) && json_type(&conf, 0) == J_OBJ) { fclose(f); return 0; }
    }
    fclose(f);
    fprintf(stderr, "direct: %s is not valid JSON\n", p);
    return -1;
}
/* OBJ's KEY, or DEF where it has none */
static const char *field(const struct json *j, int obj, const char *key, const char *def, char *out, size_t cap)
{
    if (obj < 0 || !json_str(j, json_get(j, obj, key), out, cap) || !out[0]) snprintf(out, cap, "%s", def);
    return out;
}
static const char *conf_str(int obj, const char *key, const char *def, char *out, size_t cap) { return field(&conf, obj, key, def, out, cap); }

#define OPENAI "https://api.openai.com/v1"
#define ANTHROPIC "https://api.anthropic.com/v1"
/* where OBJ's requests go, without the slash at its end */
static const char *service_url(const struct json *j, int obj, char *out, size_t cap)
{
    field(j, obj, "url", json_streq(j, json_get(j, obj, "api"), "anthropic") ? ANTHROPIC : OPENAI, out, cap);
    for (size_t l = strlen(out); l && out[l - 1] == '/'; ) out[--l] = 0;
    return out;
}

/* ---------------------------------------------------------------- which AI: the request's first word */

static int word_char(unsigned char c) { return isalnum(c) || c >= 0x80 || c == '\''; }
static const char *skip(const char *s) { while (*s && !word_char((unsigned char)*s)) s++; return s; }
/* TEXT after the words of NAME it begins with (case and punctuation aside), or NULL */
static const char *after(const char *text, const char *name)
{
    text = skip(text); name = skip(name);
    if (!*name) return NULL;
    while (*name) {
        while (word_char((unsigned char)*name)) if (tolower((unsigned char)*name++) != tolower((unsigned char)*text++)) return NULL;
        if (word_char((unsigned char)*text)) return NULL;       /* "smart" is not "smartphone" */
        name = skip(name); text = skip(text);
    }
    return text;
}
/* The route TEXT names (its token in "routes"), else the first; *REST is what is left to ask.  "Alexa", "hey" and "ask"
 * before the name are passed over.  A name with nothing after it is the question itself */
static int route_of(const char *text, const char **rest)
{
    static const char *const lead[] = { "alexa", "hey", "ask" };
    const char *t = text; int routes = json_get(&conf, 0, "routes");
    for (size_t i = 0; i < sizeof lead / sizeof *lead; i++) { const char *a = after(t, lead[i]); if (a && *a) t = a; }
    JSON_EACH(&conf, routes, r)
        JSON_EACH(&conf, json_get(&conf, r, "names"), k) {
            char name[64]; const char *a;
            if (json_str(&conf, k, name, sizeof name) && (a = after(t, name))) { *rest = *a ? a : text; return r; }
        }
    *rest = text;
    return json_first(&conf, routes);
}

/* ---------------------------------------------------------------- asking a server */

static int keep(void *arg, const void *d, size_t n)
{
    struct buf *b = arg;
    if (b->n + n > ANSWER_MAX) return 1;
    put(b, d, n);
    return b->bad;
}

/* Why a service gave no answer, for the one who asked: said aloud, and shown on the settings page */
enum trouble { T_NONE, T_CUT, T_REACH, T_KEY, T_CREDIT, T_BUSY, T_MODEL, T_DOWN, T_REFUSED, T_ODD, T_KINDS };
static const struct { const char *id, *say; } troubles[T_KINDS] = {
    [T_NONE] = { "none", "" }, [T_CUT] = { "cut", "" },
    [T_REACH] = { "unreachable", "Sorry, I can't reach %s right now." },
    [T_KEY] = { "key", "%s doesn't accept its key. Please check it on my settings page." },
    [T_CREDIT] = { "credit", "%s has no credit left, or has reached its spending limit. Please check its billing page." },
    [T_BUSY] = { "busy", "%s is getting too many requests. Please try again in a minute." },
    [T_MODEL] = { "model", "%s doesn't know the model I ask it for. Please check it on my settings page." },
    [T_DOWN] = { "down", "%s is having trouble right now. Please try again later." },
    [T_REFUSED] = { "refused", "%s didn't take that request. My settings page says why." },
    [T_ODD] = { "odd", "I didn't understand the answer from %s." },
};

/* the last one, until something works again */
static pthread_mutex_t note_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { enum trouble what; char who[80], said[240]; time_t at; } note;
static time_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

static __thread char said[240];             /* what the service itself said of this thread's last failure */
static __thread const volatile int *stopper = &stop_run;       /* ends this thread's request (a test has none) */

static void noted(enum trouble what, const char *who)
{
    if (what == T_CUT) return;
    pthread_mutex_lock(&note_lock);
    note.what = what; note.at = mono(); snprintf(note.who, sizeof note.who, "%s", who); snprintf(note.said, sizeof note.said, "%s", said);
    pthread_mutex_unlock(&note_lock);
}

/* STATUS and the body of an error.  The services put different things under one status: OpenAI's 429 is too many
 * requests or no credit (insufficient_quota), Anthropic says 400 for no credit and for a spending limit, Gemini 400 for
 * a wrong key and 429 for a used up quota */
static enum trouble trouble_of(int status, const struct buf *b)
{
    struct json j = { 0 }; char code[64] = ""; said[0] = 0;
    if (b->p && !json_parse(&j, b->p, b->n)) {
        int o = json_type(&j, 0) == J_ARR ? json_first(&j, 0) : 0, e = json_get(&j, o, "error");
        if (json_type(&j, e) == J_STR) json_str(&j, e, said, sizeof said);
        else { field(&j, e, "message", "", said, sizeof said); field(&j, e, "code", "", code, sizeof code); }
    }
    json_free(&j);
    if (status == 402 || !strcmp(code, "insufficient_quota") || !strcmp(code, "billing_hard_limit_reached") || strcasestr(said, "credit balance") ||
        strcasestr(said, "usage limits") || (status == 429 && strcasestr(said, "billing"))) return T_CREDIT;
    if (status == 401 || status == 403 || strcasestr(said, "api key not valid") || strcasestr(said, "invalid api key")) return T_KEY;
    if (status == 429) return T_BUSY;
    if (status == 404 || !strcmp(code, "model_not_found")) return T_MODEL;
    return status >= 500 ? T_DOWN : T_REFUSED;
}

/* an answer on its way: its body to DATA only when it is one, an error's kept */
struct answer { int status; struct buf *out; int (*data)(void *, const void *, size_t); void *arg; };
static int answer_head(void *arg, int status, long long length) { (void)length; ((struct answer *)arg)->status = status; return 0; }
static int answer_data(void *arg, const void *d, size_t n)
{
    struct answer *a = arg;
    return a->data && a->status >= 200 && a->status < 300 ? a->data(a->arg, d, n) : keep(a->out, d, n);
}

/* POST BODY to BASE + PATH, with the service's key as its kind wants it.  T_NONE: a 2xx, its body in OUT (or given to
 * DATA); else OUT may hold what the server said */
static enum trouble ask(const char *what, const char *base, const char *path, const char *key, int anthropic, const char *type,
               const struct buf *body, struct buf *out, int (*data)(void *, const void *, size_t), void *arg)
{
    char url[600], auth[600], err[200] = ""; const char *hdr[4]; int h = 0; struct answer a = { 0, out, data, arg };
    said[0] = 0;
    if (body->bad) { fprintf(stderr, "direct: %s: out of memory\n", what); return T_REFUSED; }
    if ((size_t)snprintf(url, sizeof url, "%s%s", base, path) >= sizeof url) { fprintf(stderr, "direct: %s: address too long\n", what); return T_REFUSED; }
    hdr[h++] = type;
    if (key[0]) {
        if ((size_t)snprintf(auth, sizeof auth, anthropic ? "x-api-key: %s" : "Authorization: Bearer %s", key) >= sizeof auth) { fprintf(stderr, "direct: %s: key too long\n", what); return T_KEY; }
        hdr[h++] = auth;
    }
    if (anthropic) hdr[h++] = "anthropic-version: 2026-10-21";
    hdr[h] = NULL;
    struct http r = { .url = url, .headers = hdr, .body = body->p, .body_len = body->n, .agent = "hassmic", .verify = 1,
                      .connect_s = 8, .total_s = 90, .stop = stopper, .head = answer_head, .data = answer_data, .arg = &a };
    int rc = http_run(&r, err, sizeof err);
    if (rc == HTTP_OK && r.status >= 200 && r.status < 300) return T_NONE;
    if (rc == HTTP_CANCELLED || rc == HTTP_ENDED) return T_CUT;
    if (rc) { fprintf(stderr, "direct: %s: %s\n", what, err); snprintf(said, sizeof said, "%s", err); return T_REACH; }
    enum trouble t = trouble_of(r.status, out);
    fprintf(stderr, "direct: %s: HTTP %d (%s)\n", what, r.status, troubles[t].id);
    if (said[0]) log_private("direct: %s said: %s", what, said);
    return t;
}

static void le(struct buf *b, uint32_t v, int bytes) { while (bytes--) { char c = (char)(v & 255); put(b, &c, 1); v >>= 8; } }

/* The request's words, "" for none.  OpenAI's /audio/transcriptions, which others speak too (Groq, local Whispers) */
static enum trouble transcribe(const int16_t *pcm, size_t n, char *text, size_t cap)
{
    static const char edge[] = "hassmic7d1f0c52e9";
    char base[256], key[400], model[100], lang[16]; struct buf b = { 0 }, out = { 0 }; struct json j = { 0 }; int o = json_get(&conf, 0, "listen");
    service_url(&conf, o, base, sizeof base); conf_str(o, "key", "", key, sizeof key);
    conf_str(o, "model", "gpt-4o-mini-transcribe", model, sizeof model); conf_str(o, "language", "", lang, sizeof lang);
    const char *const part[][2] = { { "model", model }, { "response_format", "json" }, { "language", lang } };
    for (size_t i = 0; i < 3; i++) if (part[i][1][0]) {
        puts_(&b, "--"); puts_(&b, edge); puts_(&b, "\r\nContent-Disposition: form-data; name=\""); puts_(&b, part[i][0]);
        puts_(&b, "\"\r\n\r\n"); puts_(&b, part[i][1]); puts_(&b, "\r\n");
    }
    puts_(&b, "--"); puts_(&b, edge); puts_(&b, "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"request.wav\"\r\nContent-Type: audio/wav\r\n\r\n");
    puts_(&b, "RIFF"); le(&b, (uint32_t)(36 + n * 2), 4); puts_(&b, "WAVEfmt "); le(&b, 16, 4); le(&b, 1, 2); le(&b, 1, 2);
    le(&b, RATE, 4); le(&b, RATE * 2, 4); le(&b, 2, 2); le(&b, 16, 2); puts_(&b, "data"); le(&b, (uint32_t)(n * 2), 4);
    put(&b, pcm, n * 2);
    puts_(&b, "\r\n--"); puts_(&b, edge); puts_(&b, "--\r\n");
    enum trouble rc = ask("speech to text", base, "/audio/transcriptions", key, 0, "Content-Type: multipart/form-data; boundary=hassmic7d1f0c52e9", &b, &out, NULL, NULL);
    text[0] = 0;
    if (!rc && (!out.p || json_parse(&j, out.p, out.n) || !json_str(&j, json_get(&j, 0, "text"), text, cap))) {
        if (!j.t || json_get(&j, 0, "text") < 0) { fprintf(stderr, "direct: speech to text: an answer without text\n"); rc = T_ODD; }
    }
    json_free(&j); buf_free(&b); buf_free(&out);
    return rc;
}

/* What was said in the last minutes: the worker's.  Kept in memory only */
static struct { char *q, *a; } turn[TURNS]; static int turns; static time_t turn_at;
static void forget(int n)                   /* the N oldest */
{
    for (int i = 0; i < n; i++) { free(turn[i].q); free(turn[i].a); }
    memmove(turn, turn + n, (size_t)(turns - n) * sizeof *turn); turns -= n;
}
static void remember(const char *q, const char *a)
{
    if (turns == TURNS) forget(1);
    turn[turns].q = strdup(q); turn[turns].a = strdup(a);
    if (!turn[turns].q || !turn[turns].a) { free(turn[turns].q); free(turn[turns].a); return; }
    turns++; turn_at = mono();
}

static const char prompt[] =
    "You are the voice assistant in a smart speaker. Your answer is read aloud: reply in one to three short spoken "
    "sentences unless asked for more, in plain words, without markdown, lists, links or emoji. You cannot control "
    "devices, set timers or look things up yet: say so instead of pretending. The question comes from speech "
    "recognition, so allow for misheard words.";

static void message(struct buf *b, const char *role, const char *text, int first)
{
    puts_(b, first ? "{\"role\":\"" : ",{\"role\":\""); puts_(b, role); puts_(b, "\",\"content\":"); put_json(b, text); puts_(b, "}");
}

/* ROUTE's answer to Q, the last turns sent along with EARLIER: to be freed, or NULL and *WHY */
static char *think(int route, const char *q, int earlier, enum trouble *why)
{
    char kind[24], base[256], key[400], model[100], effort[16]; static char sys[4096]; struct buf b = { 0 }, out = { 0 }, say = { 0 }; struct json j = { 0 };
    conf_str(route, "api", "openai", kind, sizeof kind);
    int claude = !strcmp(kind, "anthropic");
    service_url(&conf, route, base, sizeof base);
    conf_str(route, "key", "", key, sizeof key); conf_str(route, "model", "", model, sizeof model);
    conf_str(route, "effort", claude ? "low" : "", effort, sizeof effort);     /* a spoken answer is waited for */
    conf_str(0, "prompt", prompt, sys, sizeof sys);
    if (earlier && turns && mono() - turn_at > FORGET_S) forget(turns);
    int past = earlier ? turns : 0;
    puts_(&b, "{\"model\":"); put_json(&b, model);
    if (claude) {
        puts_(&b, ",\"max_tokens\":4096,\"output_config\":{\"effort\":"); put_json(&b, effort);     /* (thinking counts too) */
        puts_(&b, "},\"system\":"); put_json(&b, sys); puts_(&b, ",\"messages\":[");
    } else {
        if (effort[0]) { puts_(&b, ",\"reasoning_effort\":"); put_json(&b, effort); }
        puts_(&b, ",\"messages\":["); message(&b, "system", sys, 1);
    }
    for (int i = 0; i < past; i++) { message(&b, "user", turn[i].q, claude && !i); message(&b, "assistant", turn[i].a, 0); }
    message(&b, "user", q, claude && !past);
    puts_(&b, "]}");
    if (!(*why = ask(model, base, claude ? "/messages" : "/chat/completions", key, claude, "Content-Type: application/json", &b, &out, NULL, NULL))) {
        *why = T_ODD;
        if (out.p && json_parse(&j, out.p, out.n)) json_free(&j), memset(&j, 0, sizeof j);
        char *t = malloc(out.n + 1);        /* (unescaped it is never longer) */
        if (t && claude) {
            if (json_streq(&j, json_get(&j, 0, "stop_reason"), "refusal")) puts_(&say, "Sorry, I can't help with that one.");
            else JSON_EACH(&j, json_get(&j, 0, "content"), k)
                if (json_streq(&j, json_get(&j, k, "type"), "text") && json_str(&j, json_get(&j, k, "text"), t, out.n + 1)) puts_(&say, t);
        } else if (t) {
            int m = json_get(&j, json_first(&j, json_get(&j, 0, "choices")), "message");
            if (json_str(&j, json_get(&j, m, "content"), t, out.n + 1)) puts_(&say, t);
        }
        free(t);
        if (!say.n) fprintf(stderr, "direct: %s: an answer without text\n", model);
    }
    json_free(&j); buf_free(&b); buf_free(&out);
    if (say.bad || !say.n) { buf_free(&say); return NULL; }
    *why = T_NONE;
    return say.p;
}

/* ---------------------------------------------------------------- the reply */

struct speech { unsigned gen; int began, odd; char half; };

static int speech_data(void *arg, const void *d, size_t n)
{
    struct speech *s = arg; const char *p = d;
    if (!s->began) {
        pthread_mutex_lock(&core_lock);
        if (s->gen == gen) { core_tts_begin(TTS_RATE, 1, 0); s->began = 1; }
        pthread_mutex_unlock(&core_lock);
        if (!s->began) return 1;
    }
    if (core_tts_flushing()) return 1;      /* the wake word or the button cut it */
    if (s->odd && n) { char w[2] = { s->half, *p++ }; n--; s->odd = 0; core_tts_data(w, 2); }     /* a sample over two pieces */
    if (n & 1) { s->half = p[n - 1]; s->odd = 1; n--; }
    if (n) core_tts_data(p, n);
    /* half a minute ahead at most: the server waits meanwhile */
    while (core_tts_queued() > 30 * TTS_RATE * 2 && !stop_run && !core_tts_flushing()) nanosleep(&(struct timespec){ 0, 50000000 }, NULL);
    return 0;
}

/* TEXT as speech, piece by piece to DATA */
static enum trouble voice_it(const char *text, int (*data)(void *, const void *, size_t), void *arg)
{
    char base[256], key[400], model[100], voice[100], cut[SAY_MAX + 1]; struct buf b = { 0 }, out = { 0 }; int o = json_get(&conf, 0, "speak");
    size_t n = strlen(text);
    if (n > SAY_MAX) { n = SAY_MAX; while (n && ((unsigned char)text[n] & 0xc0) == 0x80) n--; }     /* a whole character */
    memcpy(cut, text, n); cut[n] = 0;
    service_url(&conf, o, base, sizeof base); conf_str(o, "key", "", key, sizeof key);
    conf_str(o, "model", "gpt-4o-mini-tts", model, sizeof model); conf_str(o, "voice", "alloy", voice, sizeof voice);
    puts_(&b, "{\"model\":"); put_json(&b, model); puts_(&b, ",\"voice\":"); put_json(&b, voice);
    puts_(&b, ",\"response_format\":\"pcm\",\"input\":"); put_json(&b, cut); puts_(&b, "}");
    enum trouble t = ask("text to speech", base, "/audio/speech", key, 0, "Content-Type: application/json", &b, &out, data, arg);
    buf_free(&b); buf_free(&out);
    return t;
}

/* 1: TEXT is (being) spoken, and the run ends with the playback */
static int speak(unsigned run, const char *text)
{
    struct speech s = { .gen = run }; enum trouble t = voice_it(text, speech_data, &s);
    if (t) noted(t, "Speaking");
    if (s.began) core_tts_end();            /* also for one cut short: main.c waits for it before the next run */
    return s.began;
}

/* ---------------------------------------------------------------- the worker */

static int mine(unsigned run) { pthread_mutex_lock(&core_lock); int r = run == gen; pthread_mutex_unlock(&core_lock); return r; }
static void failed(unsigned run) { pthread_mutex_lock(&core_lock); if (run == gen) core_error(); pthread_mutex_unlock(&core_lock); }

static void answer(unsigned run, const int16_t *pcm, size_t n)
{
    char text[2048], name[80], sorry[240]; const char *q; enum trouble t;
    if (conf_load()) { failed(run); return; }
    if ((t = transcribe(pcm, n, text, sizeof text))) {
        noted(t, "Listening");
        if (t == T_CUT || !mine(run)) return;
        snprintf(sorry, sizeof sorry, troubles[t].say, "the speech recognition");       /* (the voice may be another service) */
        if (!speak(run, sorry)) failed(run);
        return;
    }
    pthread_mutex_lock(&core_lock);
    int go = run == gen;
    if (go && !*skip(text)) { core_no_speech(); go = 0; }
    else if (go && core_transcript(text)) go = 0;           /* "stop": done, and the run is over */
    pthread_mutex_unlock(&core_lock);
    if (!go) return;
    int route = route_of(text, &q);
    if (route < 0) { fprintf(stderr, "direct: no routes in direct.json\n"); failed(run); return; }
    conf_str(route, "title", "that AI", name, sizeof name);
    LOGT(LOG_REQUESTS, "direct: asking %s\n", name);
    log_private("direct: heard: %s", text);
    char *a = think(route, q, 1, &t);
    if (!mine(run)) { free(a); return; }
    noted(t, name);
    if (a) remember(q, a);
    snprintf(sorry, sizeof sorry, troubles[t].say, name);
    if (!speak(run, a ? a : sorry)) failed(run);
    free(a);
}

static void *worker(void *arg)
{
    int16_t *pcm = arg;
    for (;;) {
        pthread_mutex_lock(&core_lock);
        while (!job) pthread_cond_wait(&wake_worker, &core_lock);
        int what = job; unsigned run = gen; size_t n = mic_n;
        job = JOB_NONE; stop_run = 0;
        memcpy(pcm, mic, n * 2);            /* the next request may begin meanwhile */
        if (what == JOB_SILENCE) core_no_speech();
        else { core_mic_off(); if (core_state() == LISTENING) core_set_state(THINKING); }
        pthread_mutex_unlock(&core_lock);
        if (what == JOB_ANSWER) answer(run, pcm, n);
    }
    return NULL;
}

/* ---------------------------------------------------------------- the settings page (web.c /api/direct) */

static atomic_int running;                  /* this start is in direct mode */
int direct_running(void) { return atomic_load(&running); }

static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;
#define ROUTES_MAX 12
#define NAMES_MAX 8

static void put_pair(struct buf *b, const char *key, const char *v) { puts_(b, ",\""); puts_(b, key); puts_(b, "\":"); put_json(b, v); }

/* J's OBJ KEY into OUT, "" for none.  -1: longer than CAP - 1, or (PLAIN) not printable ASCII without spaces */
static int take(const struct json *j, int obj, const char *key, int plain, char *out, size_t cap)
{
    int t = json_get(j, obj, key); out[0] = 0;
    if (t < 0 || json_type(j, t) == J_NULL) return 0;
    if (json_type(j, t) != J_STR || (size_t)(j->t[t].end - j->t[t].start) >= 6 * cap) return -1;
    char *big = malloc(6 * cap); int bad = !big;
    if (big) {
        json_str(j, t, big, 6 * cap); bad = strlen(big) >= cap;
        for (const char *c = big; !bad && *c; c++) bad = (unsigned char)*c < 0x20 || (plain && ((unsigned char)*c < 0x21 || (unsigned char)*c > 0x7e));
        if (!bad) strcpy(out, big);
        free(big);
    }
    return bad ? -1 : 0;
}

/* The entry of the saved settings that WHAT names ("listen", "speak", a route's number), -1 none */
static int entry(const char *what)
{
    if (!strcmp(what, "listen") || !strcmp(what, "speak")) return json_get(&conf, 0, what);
    if (!isdigit((unsigned char)what[0])) return -1;
    int n = atoi(what), i = 0;
    JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) if (i++ == n) return r;
    return -1;
}

/* What all entries have, from J's OBJ into B: address, model, key.  A key is given, or stays ("keep": the saved entry
 * whose key this one has), and then only for the address it was given for: whoever is logged in here cannot have the
 * Echo send a key it holds somewhere else.  0, or -1 and why in ERR */
static int put_service(struct buf *b, const struct json *j, int obj, const char *who, char *err, size_t cap)
{
    char url[256], key[400], model[100], keep_[16], now[256], was[256];
    if (take(j, obj, "url", 1, url, sizeof url) || (url[0] && strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) || strpbrk(url, "@?#")) {
        snprintf(err, cap, "%s: the address must start with https:// or http://", who); return -1; }
    if (take(j, obj, "model", 1, model, sizeof model)) { snprintf(err, cap, "%s: that is not a model's name", who); return -1; }
    if (take(j, obj, "key", 1, key, sizeof key)) { snprintf(err, cap, "%s: that is not a key", who); return -1; }
    if (!key[0] && !take(j, obj, "keep", 1, keep_, sizeof keep_) && keep_[0]) {
        int e = entry(keep_);
        if (e >= 0) conf_str(e, "key", "", key, sizeof key);
        if (key[0] && strcmp(service_url(j, obj, now, sizeof now), service_url(&conf, e, was, sizeof was))) {
            memset(key, 0, sizeof key); snprintf(err, cap, "%s: a new address takes its key again", who); return -1; }
    }
    if (url[0]) put_pair(b, "url", url);
    if (model[0]) put_pair(b, "model", model);
    if (key[0]) put_pair(b, "key", key);
    memset(key, 0, sizeof key);
    return 0;
}

/* every route's names so far, to find one given twice */
static int put_route(struct buf *b, const struct json *j, int r, char names[][64], int *nn, char *err, size_t cap)
{
    char title[80], api[16], effort[16]; int k = 0;
    if (take(j, r, "title", 0, title, sizeof title) || !title[0]) { snprintf(err, cap, "every AI needs a title of at most 79 letters"); return -1; }
    if (take(j, r, "api", 1, api, sizeof api) || (strcmp(api, "anthropic") && strcmp(api, "openai"))) { snprintf(err, cap, "%s: unknown kind of service", title); return -1; }
    if (take(j, r, "effort", 1, effort, sizeof effort)) { snprintf(err, cap, "%s: unknown effort", title); return -1; }
    if (json_get(j, r, "model") < 0 || !j->t[json_get(j, r, "model")].end || json_streq(j, json_get(j, r, "model"), "")) { snprintf(err, cap, "%s: which model?", title); return -1; }
    puts_(b, "{\"title\":"); put_json(b, title); put_pair(b, "api", api);
    if (effort[0]) put_pair(b, "effort", effort);
    if (put_service(b, j, r, title, err, cap)) return -1;
    puts_(b, ",\"names\":[");
    JSON_EACH(j, json_get(j, r, "names"), t) {
        char *n = names[*nn];
        if (k == NAMES_MAX) { snprintf(err, cap, "%s: at most %d names", title, NAMES_MAX); return -1; }
        if (json_type(j, t) != J_STR || j->t[t].end - j->t[t].start > 60 || !json_str(j, t, n, 64) || !*skip(n)) { snprintf(err, cap, "%s: a name must be a word or a few, of at most 60 letters", title); return -1; }
        for (int i = 0; i < *nn; i++) { const char *a = after(n, names[i]); if (a && !*a) { snprintf(err, cap, "two AIs have the name \"%s\"", n); return -1; } }
        if (k++) puts_(b, ",");
        put_json(b, n); ++*nn;
    }
    puts_(b, "]}");
    return 0;
}

int direct_save(const char *text, char *err, size_t cap)
{
    struct json j = { 0 }; struct buf b = { 0 }; char p[300], sys[4096], v[64]; int n = 0, nn = 0, rc = -1; static char names[ROUTES_MAX * NAMES_MAX + 1][64];
    err[0] = 0;
    if (json_parse(&j, text, strlen(text)) || json_type(&j, 0) != J_OBJ) { json_free(&j); snprintf(err, cap, "not understood"); return -1; }
    pthread_mutex_lock(&save_lock);
    state_path(p, sizeof p, "direct.json");
    if (!access(p, F_OK)) conf_load();      /* the keys that stay */
    static const char *const part[] = { "listen", "speak" }, *const who[] = { "Listening", "Speaking" }, *const extra[] = { "language", "voice" };
    puts_(&b, "{\"version\":1");
    for (int i = 0; i < 2; i++) {
        int o = json_get(&j, 0, part[i]);
        if (take(&j, o, extra[i], 1, v, sizeof v)) { snprintf(err, cap, "%s: that is not a %s", who[i], extra[i]); goto out; }
        puts_(&b, ",\""); puts_(&b, part[i]); puts_(&b, "\":{\"api\":\"openai\"");
        if (v[0]) put_pair(&b, extra[i], v);
        if (put_service(&b, &j, o, who[i], err, cap)) goto out;
        puts_(&b, "}");
    }
    int pt = json_get(&j, 0, "prompt");
    if (pt >= 0 && json_str(&j, pt, sys, sizeof sys)) {
        if (strlen(sys) >= sizeof sys - 4) { snprintf(err, cap, "the instructions are too long"); goto out; }
        if (sys[0]) put_pair(&b, "prompt", sys);
    }
    puts_(&b, ",\"routes\":[");
    JSON_EACH(&j, json_get(&j, 0, "routes"), r) {
        if (n == ROUTES_MAX) { snprintf(err, cap, "at most %d AIs", ROUTES_MAX); goto out; }
        if (n++) puts_(&b, ",");
        if (put_route(&b, &j, r, names, &nn, err, cap)) goto out;
    }
    puts_(&b, "]}\n");
    if (b.bad) { snprintf(err, cap, "out of memory"); goto out; }
    if (statefile_write(p, 0600, b.p, b.n)) { snprintf(err, cap, "could not be saved: %s", strerror(errno)); goto out; }
    fprintf(stderr, "direct: settings saved, %d AI%s\n", n, n == 1 ? "" : "s");
    pthread_mutex_lock(&note_lock); note.what = T_NONE; pthread_mutex_unlock(&note_lock);      /* it may be what was just put right */
    rc = 0;
out:
    conf_free();
    pthread_mutex_unlock(&save_lock);
    json_free(&j);
    if (b.p) memset(b.p, 0, b.n);
    buf_free(&b);
    return rc;
}

/* A try of one entry, asked for on the page: without the speaker, the microphones or the memory of a conversation */
static struct { int busy, seq; char what[16]; enum trouble t; char text[300]; long ms; } try_;     /* note_lock */

static int count(void *arg, const void *d, size_t n) { (void)d; *(size_t *)arg += n; return 0; }
/* Before the first switch to this mode nobody may have set the clock, and then no certificate is valid yet */
static void clock_wait(void)
{
    if (clock_synced()) return;
    sntp_enabled(1);
    for (int i = 0; i < 150 && !clock_synced(); i++) usleep(100000);
}
static void *try_thread(void *arg)
{
    char what[16], text[300] = ""; enum trouble t = T_ODD; struct timespec a, b; static const int never = 0; int e; size_t bytes = 0;
    snprintf(what, sizeof what, "%s", (char *)arg); free(arg);
    stopper = &never; said[0] = 0;
    clock_wait();
    clock_gettime(CLOCK_MONOTONIC, &a);
    if (conf_load() || (e = entry(what)) < 0) snprintf(said, sizeof said, "save it first");
    else if (!strcmp(what, "listen")) {
        int16_t *pcm = calloc(RATE, sizeof *pcm);       /* a second of silence: whether it answers, not what it hears */
        if (pcm) t = transcribe(pcm, RATE, text, sizeof text);
        free(pcm); text[0] = 0;
    } else if (!strcmp(what, "speak")) {
        t = voice_it("Hello.", count, &bytes);
        if (!t && bytes < TTS_RATE / 10) t = T_ODD;
    } else {
        char *s = think(e, "Say hello in one short sentence.", 0, &t);
        if (s) snprintf(text, sizeof text, "%s", s);
        free(s);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    pthread_mutex_lock(&note_lock);
    try_.busy = 0; try_.t = t; snprintf(try_.text, sizeof try_.text, "%s", t ? said : text);
    try_.ms = (long)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000);
    pthread_mutex_unlock(&note_lock);
    conf_free();
    return NULL;
}
int direct_try(const char *what)
{
    pthread_t t; char *w = strdup(what); int rc = -1;
    pthread_mutex_lock(&note_lock);
    if (w && !try_.busy && !pthread_create(&t, NULL, try_thread, w)) {
        pthread_detach(t); w = NULL; rc = 0;
        try_.busy = 1; try_.seq++; snprintf(try_.what, sizeof try_.what, "%s", what);
    }
    pthread_mutex_unlock(&note_lock);
    free(w);
    return rc;
}

int direct_connect(int direct)
{
    char p[300]; const char *v = direct ? "direct\n" : "home-assistant\n";
    if (direct) {
        int ok = !conf_load() && json_first(&conf, json_get(&conf, 0, "routes")) >= 0;
        conf_free();
        if (!ok) return -2;
    }
    state_path(p, sizeof p, "connect");
    if (statefile_write(p, 0666, v, strlen(v))) return -1;
    state_path(p, sizeof p, "restart");     /* root's main.sh starts hassmic again, and reads state/connect then */
    return statefile_write(p, 0666, "connection\n", 11) ? -1 : 0;
}

static void status_service(struct buf *b, int o)
{
    static const char *const f[] = { "title", "api", "url", "model", "effort", "language", "voice" }; char v[256], url[256];
    puts_(b, "{\"has_key\":"); puts_(b, conf_str(o, "key", "", v, sizeof v)[0] ? "true" : "false");
    memset(v, 0, sizeof v);
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) if (conf_str(o, f[i], "", v, sizeof v)[0]) put_pair(b, f[i], v);
    put_pair(b, "goes_to", service_url(&conf, o, url, sizeof url));
}
char *direct_status(void)
{
    struct buf b = { 0 }; char p[300], v[4096]; int n = 0;
    state_path(p, sizeof p, "direct.json");
    if (access(p, F_OK) || conf_load()) conf_free();
    puts_(&b, "{\"direct\":"); puts_(&b, direct_running() ? "true" : "false");
    put_pair(&b, "usual_prompt", prompt);
    int any = conf.t != NULL;
    put_pair(&b, "prompt", any ? conf_str(0, "prompt", "", v, sizeof v) : "");
    puts_(&b, ",\"listen\":"); status_service(&b, any ? json_get(&conf, 0, "listen") : -1);
    puts_(&b, "},\"speak\":"); status_service(&b, any ? json_get(&conf, 0, "speak") : -1);
    puts_(&b, "},\"routes\":[");
    if (any) JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) {
        int k = 0;
        if (n++) puts_(&b, ",");
        status_service(&b, r); puts_(&b, ",\"names\":[");
        JSON_EACH(&conf, json_get(&conf, r, "names"), t) if (json_str(&conf, t, v, 64)) { if (k++) puts_(&b, ","); put_json(&b, v); }
        puts_(&b, "]}");
    }
    puts_(&b, "],\"trouble\":");
    pthread_mutex_lock(&note_lock);
    if (note.what == T_NONE) puts_(&b, "null");
    else {
        snprintf(v, sizeof v, "{\"ago_s\":%ld", (long)(mono() - note.at)); puts_(&b, v);
        put_pair(&b, "what", troubles[note.what].id); put_pair(&b, "who", note.who); put_pair(&b, "said", note.said); puts_(&b, "}");
    }
    puts_(&b, ",\"test\":");
    if (!try_.seq) puts_(&b, "null");
    else {
        snprintf(v, sizeof v, "{\"seq\":%d,\"busy\":%s,\"ms\":%ld", try_.seq, try_.busy ? "true" : "false", try_.ms); puts_(&b, v);
        put_pair(&b, "on", try_.what); put_pair(&b, "what", troubles[try_.t].id); put_pair(&b, "text", try_.text); puts_(&b, "}");
    }
    pthread_mutex_unlock(&note_lock);
    puts_(&b, "}");
    conf_free();
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

void direct_start(void)
{
    atomic_store(&running, 1);
    pthread_t t; int16_t *copy = malloc(REQUEST_S * RATE * 2);
    mic = malloc(REQUEST_S * RATE * 2);
    if (!mic || !copy || pthread_create(&t, NULL, worker, copy)) { fprintf(stderr, "direct: not available\n"); return; }
    pthread_detach(t);
    conf_load();                            /* only to say at once what is wrong with it */
    pthread_mutex_lock(&core_lock);
    sntp_enabled(1);                        /* no Home Assistant gives the time, and certificates need it */
    core_link(1, 1);                        /* the way in main.c starts runs: there is always someone to ask */
    pthread_mutex_unlock(&core_lock);
}

/* Nobody connects to this mode: the port is there because main.c's loop listens on one */
static void serve(int fd) { (void)fd; }

static void print_mdns(void)                /* the settings page, for a browser that looks */
{
    printf("<?xml version=\"1.0\" standalone='no'?>\n<!DOCTYPE service-group SYSTEM \"avahi-service.dtd\">\n"
           "<service-group>\n  <name replace-wildcards=\"yes\">%s %%h</name>\n"
           "  <service><type>_http._tcp</type><port>%d</port></service>\n</service-group>\n", core_name, core_web_port);
}

const struct proto proto_direct = { .id = "direct", .port = 26055, .serve = serve, .start = start, .audio = audio, .stop = drop,
                                    .cancel = drop, .end = end, .print_mdns = print_mdns };
