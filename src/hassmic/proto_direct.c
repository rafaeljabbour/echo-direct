/* Direct mode (-P direct): the Echo answers by itself, with no Home Assistant and no PC.  A request's audio goes to a
 * speech-to-text service, the words to the AI their first word names ("smart ...", "Paul ..."), its answer to a
 * text-to-speech service, and the speech to the speaker.  Everything about it is in state/direct.json, read anew for
 * each request (docs/direct.md).
 *
 * Threads: main.c calls start, audio, end, stop and cancel with core_lock held, so none of them may wait for a server.
 * They leave a job for the one worker thread here, which holds the lock only to look at or change the run.  `gen`
 * counts runs: a worker whose run was given up meanwhile finds another number and drops what it has. */
#include <errno.h>
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "core.h"
#include "direct.h"
#include "http.h"
#include "json.h"
#include "logread.h"
#include "sntp.h"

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

static struct json conf; static char *conf_text;       /* the worker's */

static int conf_load(void)
{
    const char *d = getenv("HASSMIC_STATE"); char p[300]; long n;
    snprintf(p, sizeof p, "%s/direct.json", d ? d : "/data/local/hassmic/state");
    json_free(&conf); free(conf_text); conf_text = NULL;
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
static const char *conf_str(int obj, const char *key, const char *def, char *out, size_t cap)
{
    if (obj < 0 || !json_str(&conf, json_get(&conf, obj, key), out, cap) || !out[0]) snprintf(out, cap, "%s", def);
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

/* POST BODY to BASE + PATH, with the service's key as its kind wants it.  0: a 2xx, its body in OUT (or given to DATA) */
static int ask(const char *what, const char *base, const char *path, const char *key, int anthropic, const char *type,
               const struct buf *body, struct buf *out, int (*data)(void *, const void *, size_t), void *arg)
{
    char url[600], auth[600], err[200] = ""; const char *hdr[4]; int h = 0; size_t l = strlen(base);
    if (body->bad) { fprintf(stderr, "direct: %s: out of memory\n", what); return -1; }
    while (l && base[l - 1] == '/') l--;
    if ((size_t)snprintf(url, sizeof url, "%.*s%s", (int)l, base, path) >= sizeof url) { fprintf(stderr, "direct: %s: address too long\n", what); return -1; }
    hdr[h++] = type;
    if (key[0]) {
        if ((size_t)snprintf(auth, sizeof auth, anthropic ? "x-api-key: %s" : "Authorization: Bearer %s", key) >= sizeof auth) { fprintf(stderr, "direct: %s: key too long\n", what); return -1; }
        hdr[h++] = auth;
    }
    if (anthropic) hdr[h++] = "anthropic-version: 2026-10-21";
    hdr[h] = NULL;
    struct http r = { .url = url, .headers = hdr, .body = body->p, .body_len = body->n, .agent = "hassmic", .verify = 1,
                      .connect_s = 8, .total_s = 90, .stop = &stop_run, .data = data ? data : keep, .arg = data ? arg : out };
    int rc = http_run(&r, err, sizeof err);
    if (rc == HTTP_OK && r.status >= 200 && r.status < 300) return 0;
    if (rc == HTTP_CANCELLED || rc == HTTP_ENDED) return -1;
    if (rc) fprintf(stderr, "direct: %s: %s\n", what, err);
    else {
        fprintf(stderr, "direct: %s: HTTP %d\n", what, r.status);
        if (out && out->p) log_private("direct: %s said: %.300s", what, out->p);
    }
    return -1;
}

static void le(struct buf *b, uint32_t v, int bytes) { while (bytes--) { char c = (char)(v & 255); put(b, &c, 1); v >>= 8; } }

/* The request's words, "" for none.  OpenAI's /audio/transcriptions, which others speak too (Groq, local Whispers) */
static int transcribe(const int16_t *pcm, size_t n, char *text, size_t cap)
{
    static const char edge[] = "hassmic7d1f0c52e9";
    char base[256], key[400], model[100], lang[16]; struct buf b = { 0 }, out = { 0 }; struct json j = { 0 }; int o = json_get(&conf, 0, "listen");
    conf_str(o, "url", "https://api.openai.com/v1", base, sizeof base); conf_str(o, "key", "", key, sizeof key);
    conf_str(o, "model", "gpt-4o-mini-transcribe", model, sizeof model); conf_str(o, "language", "", lang, sizeof lang);
    const char *const field[][2] = { { "model", model }, { "response_format", "json" }, { "language", lang } };
    for (size_t i = 0; i < 3; i++) if (field[i][1][0]) {
        puts_(&b, "--"); puts_(&b, edge); puts_(&b, "\r\nContent-Disposition: form-data; name=\""); puts_(&b, field[i][0]);
        puts_(&b, "\"\r\n\r\n"); puts_(&b, field[i][1]); puts_(&b, "\r\n");
    }
    puts_(&b, "--"); puts_(&b, edge); puts_(&b, "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"request.wav\"\r\nContent-Type: audio/wav\r\n\r\n");
    puts_(&b, "RIFF"); le(&b, (uint32_t)(36 + n * 2), 4); puts_(&b, "WAVEfmt "); le(&b, 16, 4); le(&b, 1, 2); le(&b, 1, 2);
    le(&b, RATE, 4); le(&b, RATE * 2, 4); le(&b, 2, 2); le(&b, 16, 2); puts_(&b, "data"); le(&b, (uint32_t)(n * 2), 4);
    put(&b, pcm, n * 2);
    puts_(&b, "\r\n--"); puts_(&b, edge); puts_(&b, "--\r\n");
    int rc = ask("speech to text", base, "/audio/transcriptions", key, 0, "Content-Type: multipart/form-data; boundary=hassmic7d1f0c52e9", &b, &out, NULL, NULL);
    text[0] = 0;
    if (!rc && (!out.p || json_parse(&j, out.p, out.n) || !json_str(&j, json_get(&j, 0, "text"), text, cap))) {
        if (!j.t || json_get(&j, 0, "text") < 0) { fprintf(stderr, "direct: speech to text: an answer without text\n"); rc = -1; }
    }
    json_free(&j); buf_free(&b); buf_free(&out);
    return rc;
}

/* What was said in the last minutes: the worker's.  Kept in memory only */
static struct { char *q, *a; } turn[TURNS]; static int turns; static time_t turn_at;
static time_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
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

/* ROUTE's answer to Q: to be freed, or NULL */
static char *think(int route, const char *q)
{
    char kind[24], base[256], key[400], model[100], effort[16]; static char sys[4096]; struct buf b = { 0 }, out = { 0 }, say = { 0 }; struct json j = { 0 };
    conf_str(route, "api", "openai", kind, sizeof kind);
    int claude = !strcmp(kind, "anthropic");
    conf_str(route, "url", claude ? "https://api.anthropic.com/v1" : "https://api.openai.com/v1", base, sizeof base);
    conf_str(route, "key", "", key, sizeof key); conf_str(route, "model", "", model, sizeof model);
    conf_str(route, "effort", claude ? "low" : "", effort, sizeof effort);     /* a spoken answer is waited for */
    conf_str(0, "prompt", prompt, sys, sizeof sys);
    if (turns && mono() - turn_at > FORGET_S) forget(turns);
    puts_(&b, "{\"model\":"); put_json(&b, model);
    if (claude) {
        puts_(&b, ",\"max_tokens\":4096,\"output_config\":{\"effort\":"); put_json(&b, effort);     /* (thinking counts too) */
        puts_(&b, "},\"system\":"); put_json(&b, sys); puts_(&b, ",\"messages\":[");
    } else {
        if (effort[0]) { puts_(&b, ",\"reasoning_effort\":"); put_json(&b, effort); }
        puts_(&b, ",\"messages\":["); message(&b, "system", sys, 1);
    }
    for (int i = 0; i < turns; i++) { message(&b, "user", turn[i].q, claude && !i); message(&b, "assistant", turn[i].a, 0); }
    message(&b, "user", q, claude && !turns);
    puts_(&b, "]}");
    if (!ask(model, base, claude ? "/messages" : "/chat/completions", key, claude, "Content-Type: application/json", &b, &out, NULL, NULL) &&
        out.p && !json_parse(&j, out.p, out.n)) {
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
    return say.p;
}

/* ---------------------------------------------------------------- the reply */

struct speech { unsigned gen; int began, odd; char half; struct buf err; };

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

/* 1: TEXT is (being) spoken, and the run ends with the playback */
static int speak(unsigned run, const char *text)
{
    char base[256], key[400], model[100], voice[100], cut[SAY_MAX + 1]; struct buf b = { 0 }; struct speech s = { .gen = run }; int o = json_get(&conf, 0, "speak");
    size_t n = strlen(text);
    if (n > SAY_MAX) { n = SAY_MAX; while (n && ((unsigned char)text[n] & 0xc0) == 0x80) n--; }     /* a whole character */
    memcpy(cut, text, n); cut[n] = 0;
    conf_str(o, "url", "https://api.openai.com/v1", base, sizeof base); conf_str(o, "key", "", key, sizeof key);
    conf_str(o, "model", "gpt-4o-mini-tts", model, sizeof model); conf_str(o, "voice", "alloy", voice, sizeof voice);
    puts_(&b, "{\"model\":"); put_json(&b, model); puts_(&b, ",\"voice\":"); put_json(&b, voice);
    puts_(&b, ",\"response_format\":\"pcm\",\"input\":"); put_json(&b, cut); puts_(&b, "}");
    ask("text to speech", base, "/audio/speech", key, 0, "Content-Type: application/json", &b, NULL, speech_data, &s);
    buf_free(&b);
    if (s.began) core_tts_end();            /* also for one cut short: main.c waits for it before the next run */
    return s.began;
}

/* ---------------------------------------------------------------- the worker */

static int mine(unsigned run) { pthread_mutex_lock(&core_lock); int r = run == gen; pthread_mutex_unlock(&core_lock); return r; }
static void failed(unsigned run) { pthread_mutex_lock(&core_lock); if (run == gen) core_error(); pthread_mutex_unlock(&core_lock); }

static void answer(unsigned run, const int16_t *pcm, size_t n)
{
    char text[2048], name[64], sorry[160]; const char *q;
    if (conf_load() || transcribe(pcm, n, text, sizeof text)) { failed(run); return; }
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
    char *a = think(route, q);
    if (!mine(run)) { free(a); return; }
    if (a) remember(q, a);
    snprintf(sorry, sizeof sorry, "Sorry, I can't reach %s right now.", name);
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

void direct_start(void)
{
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
