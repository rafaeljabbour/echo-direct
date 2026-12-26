/* Live conversations (live.h, docs/live.md): the threads, the sound in and out, talking over the AI, its tools, the end.
 *
 * The microphone and the speaker are a call's (call.c): the gate, the echo suppressor, the gain, the jitter buffer.  The
 * messages are the provider's file's (struct live_service).
 *
 * Threads: live_talk connects on its caller's.  Then there are four until the end: `reader` (the connection), `sender`
 * (the microphone), `hands` (the tools) and `owner`, which feeds the speaker, watches the clock and cleans up.
 * Lock: `mu`, after core_lock or call.c's tx_mu, and nothing is taken or waited for under it but its own conditions. */
#include "live.h"
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "call.h"
#include "core.h"
#include "direct_mcp.h"
#include "hash.h"
#include "logread.h"
#include "tls.h"
#include "ws.h"
#include "../third_party/monocypher.h"

static const struct live_service *const services[] = { &live_gemini, &live_openai };

#define RATE CALL_RATE
#define FRAME CALL_FRAME
#define PIECE (2 * FRAME)                   /* of the microphone a message: 40 ms */
#define MIC_MAX (2 * RATE)                  /* waiting for a slow network */
#define PLAY_BLOCK (2 * RATE)               /* an answer comes faster than it plays, and waits in pieces of this size */
#define PLAY_MAX (300 * RATE)               /* ...up to this much, 9.6 MB; what comes beyond it is not played */
#define AHEAD 5                             /* frames call.c has before they play: what is still heard after a cut */
#define SETUP_S 10
#define TOOLS_S 25                          /* all the tools the AI asks for at once */
#define QUIET_MS 20000                      /* nobody says anything */
#define LONGEST_MS (10 * 60 * 1000)
#define WORDS_MS 600                        /* no more words for so long: the user has said them all */
#define JOBS 16                             /* tools waiting to run; what is asked for beyond them is refused */

enum { OFF, SETUP, TALK };
struct job { char id[100], name[80]; char *args; int last, gone; unsigned turn; };      /* args NULL: refused; the turn it is for */
struct block { struct block *next; int16_t pcm[PLAY_BLOCK]; };
struct turn { char item[100], q[1000], a[3000]; struct buf did; };      /* item: which utterance of the user's, "" the service has no names for them; did: tools_did */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t moved, mic_more, job_more;    /* anything the owner or a waiting live_talk looks at; the sender's; the tools' */
static pthread_once_t once = PTHREAD_ONCE_INIT;
static struct {
    int phase, id, ready, failed; volatile int stop; const char *why; struct live_fault fault;
    const struct live_service *sv; struct ws ws; int wired;     /* the connection stands: it may be hung up */
    char name[80], place[100], key[400]; void (*over)(const char *, const struct live_fault *); void (*kept)(const char *, const char *, const char *);
    int16_t *mic; size_t mic_at, mic_n; unsigned lost;
    struct block *play, *play_end; size_t play_at, play_to, play_n;     /* the next sample in the first block, the room in the last, how many there are */
    int play_full; long long play_got;                  /* PLAY_MAX was reached: nothing more until all is played or cut; when the last of it came */
    int gen, loud; uint32_t seq;                        /* call.c's media; the last frame given to it was no silence; how many were */
    char item[100]; long long item_in;                  /* the utterance that came last, its samples so far */
    long long began, active; int talker;                /* when somebody last said or did something; the user speaks now */
    struct turn turn[LIVE_TURNS]; unsigned turns;       /* what was said, the last ones; how many there were (turn_no) */
    char said[3000]; int voiced, cut; unsigned part_of; size_t said_at; long long part, part_in;     /* what the AI says: see live_said */
    char words[400]; long long words_at; int words_new, words_done;      /* what the user said; not looked at yet; the AI answers it already */
    int leaving, bye; long long leave_by;
    struct job *job; int jobs, given, busy; volatile int job_stop;     /* given: how many of them may run, whole batches */
} s;
static char job_now[100];                               /* mu: the tool that runs */

static void begin_once(void)
{
    pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC);    /* (the wall clock may jump meanwhile) */
    pthread_cond_init(&moved, &a); pthread_cond_init(&mic_more, &a); pthread_cond_init(&job_more, &a);
    pthread_condattr_destroy(&a);
}
static void wait_ms(pthread_cond_t *c, long long ms)    /* mu held */
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += (time_t)(ms / 1000); t.tv_nsec += (long)(ms % 1000) * 1000000;
    if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
    pthread_cond_timedwait(c, &mu, &t);
}
static long long limit(const char *env, long long ms) { const char *e = getenv(env); return e ? atoll(e) : ms; }     /* (the tests are in a hurry) */

/* ---------------------------------------------------------------- the sample rates */

/* From one rate to another by way of 48 kHz, through a low pass at 7.4 kHz: speech, without the hiss that a plain
 * skipping of samples makes of an "s".  hist: the last samples in, the newest first */
#define TAPS 72
struct rate { int up, down, phase; float hist[TAPS]; };
static float pass[TAPS];
static void rate_init(struct rate *r, int from, int to)
{
    memset(r, 0, sizeof *r); r->up = 48000 / from; r->down = 48000 / to;
    for (int i = 0; i < TAPS; i++) {
        double x = i - (TAPS - 1) / 2.0, w = 0.54 - 0.46 * cos(2 * M_PI * i / (TAPS - 1));
        pass[i] = (float)(sin(2 * M_PI * 7400 / 48000 * x) / (M_PI * x) * w);       /* (x is never 0: TAPS is even) */
    }
}
static size_t rate_max(const struct rate *r, size_t n) { return n * (size_t)r->up / (size_t)r->down + 1; }
static size_t rate_run(struct rate *r, const int16_t *in, size_t n, int16_t *out)
{
    size_t k = 0; int len = TAPS / r->up;
    if (r->up == r->down) { memcpy(out, in, n * 2); return n; }
    for (size_t i = 0; i < n; i++) {
        memmove(r->hist + 1, r->hist, (size_t)(len - 1) * sizeof *r->hist); r->hist[0] = in[i];
        for (; r->phase < r->up; r->phase += r->down) {
            float v = 0;
            for (int t = 0; t < len; t++) v += r->hist[t] * pass[t * r->up + r->phase];
            v *= (float)r->up;
            out[k++] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : lrintf(v));
        }
        r->phase -= r->up;
    }
    return k;
}
static struct rate mic_rate, play_rate;     /* the sender's (before it, live_talk's); the reader's */

/* ---------------------------------------------------------------- what others may do to it */

static void halt(const char *why)           /* mu held */
{
    if (s.stop) return;
    s.stop = 1; s.job_stop = 1; s.why = why;
    if (s.phase == SETUP && s.wired) ws_hang_up(&s.ws);
    pthread_cond_broadcast(&moved); pthread_cond_broadcast(&mic_more); pthread_cond_broadcast(&job_more);
}
int live_stop(const char *why)
{
    pthread_mutex_lock(&mu);
    int was = s.phase != OFF && !s.stop;
    if (was) halt(why);
    pthread_mutex_unlock(&mu);
    return was;
}
void live_cancel(void)
{
    pthread_mutex_lock(&mu);
    if (s.phase == SETUP) halt("given up");
    pthread_mutex_unlock(&mu);
}
int live_on(void) { pthread_mutex_lock(&mu); int on = s.phase != OFF; pthread_mutex_unlock(&mu); return on; }

static void leave(int bye, long long ms)    /* mu held */
{
    if (!s.leaving || bye) s.leave_by = tls_now_ms() + ms;
    s.leaving = 1; s.bye |= bye;
    pthread_cond_broadcast(&moved);
}
void live_goodbye(struct buf *out)
{
    pthread_mutex_lock(&mu);
    int on = s.phase == TALK;
    if (on) leave(1, QUIET_MS);
    pthread_mutex_unlock(&mu);
    puts_(out, on ? "{\"ending\":true}" : "{\"error\":\"there is no live conversation\"}");
}

const char *live_named(const char *service)
{
    for (size_t i = 0; i < sizeof services / sizeof *services; i++) if (!strcmp(services[i]->id, service)) return services[i]->called;
    return NULL;
}
void live_services(struct buf *b)
{
    for (size_t i = 0; i < sizeof services / sizeof *services; i++) {
        const struct live_service *v = services[i];
        puts_(b, i ? ",{\"id\":" : "[{\"id\":"); put_json(b, v->id); puts_(b, ",\"model\":"); put_json(b, v->model); puts_(b, ",\"models\":"); put_json(b, v->models);
        puts_(b, ",\"voices\":"); put_json(b, v->voices); puts_(b, "}");
    }
    puts_(b, "]");
}

/* ---------------------------------------------------------------- what the provider's file calls */

int live_send(struct buf *b)
{
    int rc = b->bad || !b->n ? -1 : ws_send(&s.ws, WS_TEXT, b->p, b->n);     /* (one that fails ends the connection: the reader sees it) */
    if (b->bad) fprintf(stderr, "direct: live: out of memory, a message not sent\n");
    buf_free(b);
    return rc;
}
void live_ready(void) { pthread_mutex_lock(&mu); s.ready = 1; pthread_mutex_unlock(&mu); }

void live_failed(int status, const char *code, const char *said)
{
    pthread_mutex_lock(&mu);
    if (!s.failed && !s.stop) {
        s.failed = 1; s.fault.status = status;
        snprintf(s.fault.code, sizeof s.fault.code, "%s", code); snprintf(s.fault.said, sizeof s.fault.said, "%s", said);
        halt("a fault of the service");
    }
    pthread_mutex_unlock(&mu);
}
char *live_string(const struct json *j, int t)
{
    if (json_type(j, t) != J_STR) return NULL;
    size_t cap = (size_t)(j->t[t].end - j->t[t].start) + 1; char *d = malloc(cap);
    if (d) json_str(j, t, d, cap);
    return d;
}

/* The sound that waits for the speaker, all with mu held.  The reader never waits for room in it: what else the service
 * says ("the user talks over you") comes behind the sound */
static void play_clear(void)
{
    while (s.play) { struct block *b = s.play; s.play = b->next; free(b); }
    s.play_end = NULL; s.play_n = 0; s.play_full = 0;
}
static size_t play_put(const int16_t *pcm, size_t n)        /* how many of them were taken */
{
    size_t at = 0;
    while (at < n && !s.play_full) {
        if (!s.play_end || s.play_to == PLAY_BLOCK) {
            struct block *b = s.play_n < PLAY_MAX ? malloc(sizeof *b) : NULL;
            if (!b) { s.play_full = 1; fprintf(stderr, "direct: live: %zu s of an answer wait already, the rest of it is left out\n", s.play_n / RATE); break; }
            b->next = NULL;
            if (s.play_end) s.play_end->next = b; else { s.play = b; s.play_at = 0; }
            s.play_end = b; s.play_to = 0;
        }
        size_t m = n - at < PLAY_BLOCK - s.play_to ? n - at : PLAY_BLOCK - s.play_to;
        memcpy(s.play_end->pcm + s.play_to, pcm + at, m * 2); s.play_to += m; s.play_n += m; at += m;
    }
    return at;
}
static void play_take(int16_t *out, size_t n)               /* n: no more than there are */
{
    while (n) {
        size_t m = n < PLAY_BLOCK - s.play_at ? n : PLAY_BLOCK - s.play_at;
        memcpy(out, s.play->pcm + s.play_at, m * 2); out += m; n -= m; s.play_at += m; s.play_n -= m;
        if (s.play_at == PLAY_BLOCK) { struct block *b = s.play; s.play = b->next; s.play_at = 0; if (!s.play) s.play_end = NULL; free(b); }
    }
    if (!s.play_n) s.play_full = 0;
}

/* What was said, in turns, for the questions after the conversation (mu held; nothing changes any more after a stop).
 * The user's words and the AI's come as text of their own, before or after the sound they belong to: an answer goes to the
 * turn that was the last one when its sound began */
static struct turn *turn_no(unsigned n) { return n && n <= s.turns && s.turns - n < LIVE_TURNS ? &s.turn[n % LIVE_TURNS] : NULL; }
static struct turn *turn_new(const char *item)
{
    struct turn *t = &s.turn[++s.turns % LIVE_TURNS];
    buf_free(&t->did); memset(t, 0, sizeof *t); snprintf(t->item, sizeof t->item, "%s", item);
    return t;
}
static struct turn *turn_of(const char *item)               /* an utterance of the user's: its turn, or a new one */
{
    for (unsigned n = s.turns; *item && turn_no(n); n--) if (!strcmp(turn_no(n)->item, item)) return turn_no(n);
    struct turn *t = turn_no(s.turns);
    return *item || !t || t->a[0] ? turn_new(item) : t;
}
static void add(char *text, size_t cap, const char *more, size_t n)      /* whole characters, as many as there is room for */
{
    size_t l = strlen(text);
    if (!l) while (n && *more == ' ') { more++; n--; }
    if (n > cap - 1 - l) { n = cap - 1 - l; while (n && ((unsigned char)more[n] & 0xc0) == 0x80) n--; }
    memcpy(text + l, more, n); text[l + n] = 0;
}
static size_t share(const char *text, int percent)          /* so much of TEXT, in whole words */
{
    size_t n = strlen(text) * (size_t)percent / 100;
    if (percent < 100) while (n && text[n] != ' ') n--;
    return n;
}
static void said_all(void)                  /* s.said is what this piece of the AI's voice says; s.cut: only so much of it was heard */
{
    struct turn *t = turn_no(s.voiced ? s.part_of : s.turns);
    if (s.said[0]) log_private("direct: live: said: %s", s.said);
    if (t && s.said[0]) {
        if (t->a[0]) add(t->a, sizeof t->a, " ", 1);
        s.said_at = strlen(t->a);
        add(t->a, sizeof t->a, s.said, s.cut ? share(s.said, s.cut - 1) : strlen(s.said));
    }
    s.said[0] = 0; s.voiced = s.cut = 0;
}
/* LEFT samples of it will not be heard.  Its text is there already, or still to come */
static void said_cut(long long left)
{
    struct turn *t = turn_no(s.part_of); long long heard = s.part_in - left;
    if (left <= 0 || !s.part) return;
    int percent = heard > 0 ? (int)(heard * 100 / s.part) : 0;
    if (s.voiced) s.cut = percent + 1;
    else if (t && s.said_at <= strlen(t->a)) t->a[s.said_at + share(t->a + s.said_at, percent)] = 0;
}
void live_said(const char *words, int whole)
{
    pthread_mutex_lock(&mu);
    if (!s.stop) { add(s.said, sizeof s.said, words, strlen(words)); if (whole) said_all(); }
    pthread_mutex_unlock(&mu);
}

void live_voice(const char *b64, size_t n, const char *item)
{
    uint8_t *raw = malloc(n / 4 * 3 + 4); long got = raw ? b64_decode(b64, n, raw, n / 4 * 3 + 4) : -1; size_t k = got > 4 ? (size_t)got / 2 : 0;
    int16_t *pcm = k ? malloc(rate_max(&play_rate, k) * 2) : NULL;      /* (Gemini begins with pieces of a sample or two of nothing) */
    k = pcm ? rate_run(&play_rate, (const int16_t *)raw, k, pcm) : 0;
    pthread_mutex_lock(&mu);
    if (!s.stop) {
        int other = strcmp(s.item, item);
        if (other) { snprintf(s.item, sizeof s.item, "%s", item); s.item_in = 0; }
        if (k && (other || !s.voiced)) { s.voiced = 1; s.cut = 0; s.part_of = s.turns; s.part = s.part_in = 0; }
        size_t in = play_put(pcm, k);
        s.item_in += (long long)in; s.part_in += (long long)in; s.part += (long long)k;
        s.words_done = 1; s.play_got = s.active = tls_now_ms();
        pthread_cond_broadcast(&moved);
    }
    pthread_mutex_unlock(&mu);
    free(raw); free(pcm);
}

/* mu held, ST read before: samples that were given to the speaker or wait for it, and are not heard yet */
static long long unheard(const struct call_stats *st)
{
    int32_t ahead = (int32_t)(s.seq - st->played);
    return (long long)s.play_n + (ahead > 0 ? (long long)ahead * FRAME : 0);
}
int live_cut(char *item, size_t cap)
{
    struct call_stats st; call_stats(&st);
    pthread_mutex_lock(&mu);
    long long left = unheard(&st), heard = s.item_in - left - 2 * FRAME;        /* (40 ms wait in the mixer) */
    if (item) snprintf(item, cap, "%s", s.item);
    if (!s.stop) said_cut(left);
    play_clear(); s.active = tls_now_ms();
    pthread_cond_broadcast(&moved);
    pthread_mutex_unlock(&mu);
    if (left > 0) LOGT(LOG_REQUESTS, "direct: live: talked over, %lld ms not said\n", left * 1000 / RATE);
    return left <= 0 ? -1 : heard > 0 ? (int)(heard * 1000 / RATE) : 0;
}

void live_talker(int on, const char *item)
{
    pthread_mutex_lock(&mu);
    s.talker = on; s.active = tls_now_ms();
    if (on && *item && !s.stop) turn_of(item);
    pthread_mutex_unlock(&mu);
}

void live_heard(const char *words, const char *item)
{
    long long now = tls_now_ms();
    pthread_mutex_lock(&mu);
    if (!s.stop) {
        struct turn *t = turn_of(item); add(t->q, sizeof t->q, words, strlen(words));
        if (s.words_done || now - s.words_at > 3000) { s.words[0] = 0; s.words_done = 0; }
        size_t l = strlen(s.words); snprintf(s.words + l, sizeof s.words - l, "%s", words);
        s.words_at = s.active = now; s.words_new = 1;
        pthread_cond_broadcast(&moved);
    }
    pthread_mutex_unlock(&mu);
}

void live_tool(const char *id, const char *name, const char *args)
{
    pthread_mutex_lock(&mu);
    struct job *more = s.stop ? NULL : realloc(s.job, (size_t)(s.jobs + 1) * sizeof *more);
    if (more) {
        struct job *j = &more[s.jobs]; s.job = more; memset(j, 0, sizeof *j); j->turn = s.turns;
        snprintf(j->id, sizeof j->id, "%s", id); snprintf(j->name, sizeof j->name, "%s", name);
        if (s.jobs++ < JOBS) j->args = strdup(args[0] ? args : "{}");
    }
    pthread_mutex_unlock(&mu);
}
void live_tools_go(void)
{
    pthread_mutex_lock(&mu);
    if (s.jobs) s.job[s.jobs - 1].last = 1;
    s.given = s.jobs;
    pthread_cond_broadcast(&job_more);
    pthread_mutex_unlock(&mu);
}
void live_untool(const char *id)
{
    pthread_mutex_lock(&mu);
    for (int i = 0; i < s.jobs; i++) if (!strcmp(s.job[i].id, id)) s.job[i].gone = 1;
    if (!strcmp(job_now, id)) s.job_stop = 1;
    pthread_mutex_unlock(&mu);
}
void live_leaving(int seconds)
{
    fprintf(stderr, "direct: live: the service closes in %d s\n", seconds);
    pthread_mutex_lock(&mu); leave(0, seconds > 2 ? (seconds - 1) * 1000LL : 1000); pthread_mutex_unlock(&mu);
}

/* ---------------------------------------------------------------- the threads */

/* One message from the service: 0, or -1: there are no more */
static int message(void)
{
    int op; uint8_t *d; size_t n; struct json j = { 0 };
    int r = ws_recv(&s.ws, &op, &d, &n);
    if (r <= 0) return -1;
    if (r == 2 || json_parse(&j, (const char *)d, n) || json_type(&j, 0) != J_OBJ) fprintf(stderr, "direct: live: a message that is not understood\n");
    else s.sv->event(&j);
    json_free(&j);
    return 0;
}
/* The connection ended by itself: as a fault.  A reason without a space is a code ("invalid_request_error.invalid_api_key") */
static void closed(struct live_fault *f)
{
    const char *why = s.ws.why, *dot = strrchr(why, '.');
    static const struct { int code, status; } as[] = { { 1002, 400 }, { 1003, 400 }, { 1007, 400 }, { 1008, 400 }, { 1009, 400 }, { 1011, 500 }, { 1012, 503 }, { 1013, 503 } };
    f->status = s.ws.code >= 3000 ? 400 : 0;
    for (size_t i = 0; i < sizeof as / sizeof *as; i++) if (as[i].code == s.ws.code) f->status = as[i].status;
    snprintf(f->said, sizeof f->said, "%s", why[0] ? why : "the connection was closed");
    if (!strchr(why, ' ')) snprintf(f->code, sizeof f->code, "%.63s", dot ? dot + 1 : why);
    fprintf(stderr, "direct: live: the service closed the connection (%d)\n", s.ws.code);
}

static void *reader(void *arg)
{
    (void)arg;
    while (!message()) ;
    pthread_mutex_lock(&mu);
    if (!s.stop) {
        if (!s.leaving && s.ws.code != 1000) { closed(&s.fault); s.failed = 1; }
        halt("the service");
    }
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* PCM to the service, at its rate */
static int send_pcm(const int16_t *pcm, size_t n)
{
    int16_t at_rate[PIECE * 3 + 1]; char b64[(sizeof at_rate + 2) / 3 * 4 + 1]; struct buf b = { 0 };
    size_t k = rate_run(&mic_rate, pcm, n, at_rate);
    b64_encode(at_rate, k * 2, b64, 0, 1);
    s.sv->audio(&b, b64);
    return live_send(&b);
}
static void *sender(void *arg)
{
    int16_t piece[PIECE]; (void)arg;
    for (;;) {
        pthread_mutex_lock(&mu);
        while (!s.stop && s.mic_n < PIECE) pthread_cond_wait(&mic_more, &mu);
        int stop = s.stop;
        for (size_t i = 0; !stop && i < PIECE; i++) piece[i] = s.mic[(s.mic_at + i) % MIC_MAX];
        if (!stop) { s.mic_at = (s.mic_at + PIECE) % MIC_MAX; s.mic_n -= PIECE; }
        pthread_mutex_unlock(&mu);
        if (stop || send_pcm(piece, PIECE)) return NULL;
    }
}
/* call.c's sending thread, its tx_mu held: a frame of the microphone.  ARG: which conversation (one may come after the end) */
static void mic_frame(const uint8_t *frame, size_t len, uint32_t seq, void *arg)
{
    const int16_t *f = (const int16_t *)frame; (void)seq;
    pthread_mutex_lock(&mu);
    if (s.phase == TALK && !s.stop && (int)(intptr_t)arg == s.id && len == CALL_PCM_BYTES) {
        if (s.mic_n + FRAME > MIC_MAX) { s.mic_at = (s.mic_at + FRAME) % MIC_MAX; s.mic_n -= FRAME; s.lost++; }
        for (size_t i = 0; i < FRAME; i++) s.mic[(s.mic_at + s.mic_n + i) % MIC_MAX] = f[i];
        s.mic_n += FRAME;
        if (s.mic_n >= PIECE) pthread_cond_signal(&mic_more);
    }
    pthread_mutex_unlock(&mu);
}

/* What tool J TOLD, into its turn, in place of what was noted at AT (-1: nothing yet).  Where it is now */
static long did(const struct job *j, const struct json *a, const char *told, long at)
{
    pthread_mutex_lock(&mu);
    struct turn *t = s.stop ? NULL : turn_no(j->turn);
    if (t) {
        if (at >= 0 && t->did.p) t->did.p[t->did.n = (size_t)at] = 0;
        at = (long)t->did.n; tools_did(&t->did, j->name, a, 0, told);
    }
    pthread_mutex_unlock(&mu);
    return at;
}
static void run_tool(const struct job *j, const struct limit *l, struct buf *out)
{
    struct json a = { 0 };
    if (!j->args) puts_(out, "{\"error\":\"too many tools at once: this one was not run\"}");
    else if (json_parse(&a, j->args, strlen(j->args)) || json_type(&a, 0) != J_OBJ) puts_(out, "{\"error\":\"the arguments were not valid JSON\"}");
    else {
        /* the conversation may end while it runs, and what was said and done is kept at once then (keep) */
        long at = did(j, &a, "{\"error\":\"the conversation ended meanwhile: it may have been done or not\"}", -1);
        tools_run(j->name, &a, 0, s.place, l, out);
        did(j, &a, out->p, at);
    }
    if (out->bad || !out->n) { buf_free(out); puts_(out, "{\"error\":\"no memory\"}"); }
    json_free(&a);
}
struct done { char id[100], name[80]; struct buf out; };
/* The answers of all the tools that were asked for together; freed here */
static void tell(struct done *d, int n, int quiet)
{
    struct live_told *t = n && !quiet ? malloc((size_t)n * sizeof *t) : NULL;
    for (int i = 0; t && i < n; i++) t[i] = (struct live_told){ d[i].id, d[i].name, d[i].out.p ? d[i].out.p : "{}" };
    if (t) s.sv->told(t, n);
    for (int i = 0; i < n; i++) buf_free(&d[i].out);
    free(t); free(d);
}
static void *hands(void *arg)
{
    struct job j; struct done *d = NULL; int n = 0, more = 0; struct limit l = { &s.job_stop, 0 }; (void)arg;       /* more: these are not all yet */
    for (;;) {
        pthread_mutex_lock(&mu);
        s.busy = more;
        while (!s.stop && !s.given) pthread_cond_wait(&job_more, &mu);
        if (s.stop) { pthread_mutex_unlock(&mu); break; }
        j = s.job[0]; memmove(s.job, s.job + 1, sizeof *s.job * (size_t)--s.jobs); s.given--;
        s.busy = 1; s.job_stop = 0; snprintf(job_now, sizeof job_now, "%s", j.id);
        pthread_mutex_unlock(&mu);
        struct buf out = { 0 };
        if (!more) l.end = limit_now() + TOOLS_S * 1000;
        if (!j.gone) run_tool(&j, &l, &out);
        free(j.args);
        pthread_mutex_lock(&mu);
        int gone = j.gone || s.job_stop, quiet = s.bye; job_now[0] = 0; s.active = tls_now_ms();
        pthread_mutex_unlock(&mu);
        struct done *a = gone ? NULL : realloc(d, (size_t)(n + 1) * sizeof *a);
        if (!a) buf_free(&out);
        else { d = a; a = &d[n++]; a->out = out; snprintf(a->id, sizeof a->id, "%s", j.id); snprintf(a->name, sizeof a->name, "%s", j.name); }
        more = !j.last;
        if (more) continue;
        tell(d, n, quiet);                  /* (after a goodbye there is nothing more to say) */
        d = NULL; n = 0;
    }
    tell(d, n, 1);
    return NULL;
}

/* The next frame for the speaker: 0 there is none yet */
static int next_frame(int16_t *f)
{
    pthread_mutex_lock(&mu);
    size_t n = s.play_n < FRAME ? s.play_n : FRAME; int give = 0;
    if (n == FRAME || (n && tls_now_ms() - s.play_got > 60)) {
        memset(f, 0, FRAME * 2); play_take(f, n); s.loud = 1; give = 1;
    } else if (!n && s.loud) { memset(f, 0, FRAME * 2); s.loud = 0; give = 1; }     /* call.c repeats the last frame while none comes */
    if (give) s.seq++;
    pthread_mutex_unlock(&mu);
    return give;
}
static int feed(void)                       /* 1: something plays */
{
    int16_t f[FRAME]; struct call_stats st; call_stats(&st);
    int32_t ahead = (int32_t)(s.seq - st.played);       /* (seq is written by this thread only) */
    while (ahead < AHEAD) {
        uint32_t seq = s.seq;
        if (!next_frame(f)) break;
        call_rx(s.gen, seq, (const uint8_t *)f, sizeof f); ahead++;
    }
    return ahead > 0;
}
/* The clock, PLAYS: the AI is speaking.  Whether the user's words are a "stop" is the core's to say, without mu */
static void watch(int plays)
{
    char words[sizeof s.words] = ""; long long now = tls_now_ms();
    pthread_mutex_lock(&mu);
    if (plays || s.play_n || s.jobs || s.busy || (s.talker && now - s.active < 60000)) { if (!s.talker) s.active = now; }
    else if (now - s.active > limit("HASSMIC_LIVE_QUIET_MS", QUIET_MS)) halt("silence");
    else if (s.leaving && now - s.active > (s.bye ? 1000 : 2500)) halt(s.bye ? "goodbye" : "the service");
    if (s.leaving && now > s.leave_by) halt(s.bye ? "goodbye" : "the service");
    if (now - s.began > limit("HASSMIC_LIVE_MAX_MS", LONGEST_MS)) halt("the longest a conversation may last");
    if (s.words_new && now - s.words_at > WORDS_MS) { s.words_new = 0; snprintf(words, sizeof words, "%s", s.words); }
    pthread_mutex_unlock(&mu);
    if (!words[0]) return;
    log_private("direct: live: heard: %s", words);
    pthread_mutex_lock(&core_lock); int stop = core_talk_stop(words); pthread_mutex_unlock(&core_lock);
    if (stop) live_stop("said stop");
}

static void reset(void)                     /* mu held: no conversation */
{
    for (int i = 0; i < s.jobs; i++) free(s.job[i].args);
    free(s.job); free(s.mic); play_clear();
    for (int i = 0; i < LIVE_TURNS; i++) buf_free(&s.turn[i].did);
    int id = s.id; memset(&s, 0, sizeof s); s.id = id;
    pthread_cond_broadcast(&moved);
}
/* What was said, to whoever keeps it, before anything that may take a moment: the next question may come at once */
static void keep(void)
{
    struct call_stats st; call_stats(&st);
    pthread_mutex_lock(&mu); said_cut(unheard(&st)); said_all(); pthread_mutex_unlock(&mu);
    for (unsigned n = s.turns < LIVE_TURNS ? 1 : s.turns - LIVE_TURNS + 1; s.kept && n <= s.turns; n++)     /* (s.stop: nobody writes there now) */
        s.kept(turn_no(n)->q, turn_no(n)->did.bad ? NULL : turn_no(n)->did.p, turn_no(n)->a);
}
static void *owner(void *arg)
{
    pthread_t t[3]; void *(*const run[3])(void *) = { reader, sender, hands }; int n = 0; (void)arg;
    while (n < 3 && !pthread_create(&t[n], NULL, run[n], NULL)) n++;
    if (n < 3) live_stop("no memory for its threads");
    for (;;) {
        int plays = feed();
        watch(plays);
        pthread_mutex_lock(&mu);
        int stop = s.stop;
        if (!stop) wait_ms(&moved, plays ? 20 : s.words_new || s.leaving || s.play_n ? 60 : 1000);
        pthread_mutex_unlock(&mu);
        if (stop) break;
    }
    keep();
    /* the room is closed and the Echo silent before anything that may take a moment */
    call_end(s.gen); core_call(CALL_TALK, CALL_IDLE, s.name, 1); call_release(CALL_TALK);
    fprintf(stderr, "direct: live: ended after %lld s: %s\n", (tls_now_ms() - s.began) / 1000, s.why);
    if (s.lost) fprintf(stderr, "direct: live: the network was too slow, %u ms of the microphone not sent\n", s.lost * 20);
    ws_send(&s.ws, WS_CLOSE, "\x03\xe8", 2); ws_hang_up(&s.ws);
    while (n) pthread_join(t[--n], NULL);
    ws_close(&s.ws);
    void (*over)(const char *, const struct live_fault *) = s.over; struct live_fault f = s.fault; int failed = s.failed; char name[sizeof s.name];
    mask_key(f.said, strlen(f.said), s.key);
    snprintf(name, sizeof name, "%s", s.name);
    pthread_mutex_lock(&mu); reset(); pthread_mutex_unlock(&mu);
    if (over) over(name, failed ? &f : NULL);
    return NULL;
}

/* ---------------------------------------------------------------- the start */

static int fault(struct live_fault *f, int status, const char *said) { f->status = status; snprintf(f->said, sizeof f->said, "%s", said); return -1; }

/* This conversation's turn: one before it has a moment to end */
static int take(const struct live_ask *a, struct live_fault *f)
{
    const struct live_service *sv = NULL; int rc = 0;
    pthread_once(&once, begin_once);
    memset(f, 0, sizeof *f);
    for (size_t i = 0; i < sizeof services / sizeof *services; i++) if (!strcmp(services[i]->id, a->service)) sv = services[i];
    if (!sv) return fault(f, 400, "no such live service");
    pthread_mutex_lock(&mu);
    for (long long until = tls_now_ms() + 5000; s.phase != OFF && tls_now_ms() < until; ) wait_ms(&moved, 100);
    if (s.phase != OFF) rc = fault(f, LIVE_BUSY, "the last conversation is still ending");
    else if (!(s.mic = malloc(MIC_MAX * 2))) { reset(); rc = fault(f, 503, "no memory"); }
    else {
        s.phase = SETUP; s.id++; s.sv = sv; s.over = a->over; s.kept = a->kept; s.ws.fd = -1;
        snprintf(s.name, sizeof s.name, "%s", a->name); snprintf(s.place, sizeof s.place, "%s", a->place); snprintf(s.key, sizeof s.key, "%s", a->key);
        rate_init(&mic_rate, RATE, sv->rate_in); rate_init(&play_rate, sv->rate_out, RATE);
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

/* HOST, PORT and the rest of the address of an http or https URL: 1 for https, 0, or -1 */
static int address(const char *url, char *host, size_t cap, int *port, const char **path)
{
    int tls = !strncmp(url, "https://", 8), v6; const char *h = url + (tls ? 8 : 7), *e;
    if (!tls && strncmp(url, "http://", 7)) return -1;
    if ((v6 = *h == '[')) h++;
    size_t n = strcspn(h, v6 ? "]" : ":/");
    if (!n || n >= cap) return -1;
    memcpy(host, h, n); host[n] = 0; e = h + n + v6;
    *port = *e == ':' ? atoi(e + 1) : tls ? 443 : 80;
    *path = e + strcspn(e, "/");
    return tls;
}
static int dial(const struct live_ask *a, const char *model, struct live_fault *f)
{
    char host[256], auth[600]; const char *base, *const headers[] = { auth, "User-Agent: hassmic", NULL }; struct buf path = { 0 }; int port, status, rc;
    int tls = address(a->url, host, sizeof host, &port, &base);
    if (tls < 0) return fault(f, 400, "its address is no http or https address");
    if ((size_t)snprintf(auth, sizeof auth, s.sv->auth, a->key) >= sizeof auth) return fault(f, 401, "the key is too long");
    s.sv->address(&path, base, model);
    rc = path.bad ? fault(f, 503, "no memory") : ws_dial(&s.ws, &(struct ws_dial){ .host = host, .port = port, .tls = tls, .path = path.p, .headers = headers, .stop = &s.stop }, &status, f->said, sizeof f->said);
    if (rc && !path.bad) f->status = status;
    crypto_wipe(auth, sizeof auth); buf_free(&path);
    return rc;
}
/* Connected, and the service ready */
static int reach(const struct live_ask *a, struct live_fault *f)
{
    const char *model = a->model[0] ? a->model : s.sv->model, *voice = a->voice[0] ? a->voice : s.sv->voice; struct buf tools = { 0 };
    if (dial(a, model, f)) return -1;
    pthread_mutex_lock(&mu); s.wired = 1; int stop = s.stop; pthread_mutex_unlock(&mu);
    ws_timeout(&s.ws, SETUP_S);
    tools_list(&tools, s.sv->tools);
    int lent = a->lent && mcp_list(&tools, s.sv->tools) > 0;
    if (!stop && !tools.bad) s.sv->hello(model, voice, a->about, tools.p);
    buf_free(&tools);
    for (long long until = tls_now_ms() + SETUP_S * 1000; !s.ready && !s.stop; ) {
        if (tls_now_ms() > until) return fault(f, 0, "it did not get ready in time");
        if (message() && !s.stop) { closed(f); f->lent = lent; return -1; }
    }
    if (s.failed) *f = s.fault;
    f->lent = lent;
    ws_timeout(&s.ws, 0);
    return s.stop ? -1 : 0;
}
static int give_back(struct live_fault *f)      /* what was taken, after a failure or a try */
{
    pthread_mutex_lock(&mu); s.wired = 0; int cut = s.stop && !s.failed; pthread_mutex_unlock(&mu);
    if (s.ws.fd >= 0) ws_close(&s.ws);
    mask_key(f->said, strlen(f->said), s.key);
    pthread_mutex_lock(&mu); reset(); pthread_mutex_unlock(&mu);
    if (cut) { memset(f, 0, sizeof *f); f->status = LIVE_CUT; }
    return -1;
}

int live_try(const struct live_ask *a, struct live_fault *f)
{
    if (take(a, f)) return -1;
    int rc = reach(a, f);
    give_back(rc ? f : &(struct live_fault){ 0 });
    return rc;
}
int live_talk(const struct live_ask *a, const volatile int *stop, struct live_fault *f)
{
    pthread_t t; int gen, go;
    if (call_claimed() != CALL_NOBODY && call_claimed() != CALL_TALK) { memset(f, 0, sizeof *f); return fault(f, LIVE_BUSY, "I'm in a call"); }
    if (take(a, f)) return -1;
    if (*stop) live_cancel();
    if (reach(a, f)) return give_back(f);
    if (a->first) {
        pthread_mutex_lock(&mu); struct turn *said = turn_new(""); add(said->q, sizeof said->q, a->first, strlen(a->first)); pthread_mutex_unlock(&mu);
        s.sv->text(a->first);
    }
    for (size_t i = 0; i < a->n && !s.stop; i += PIECE) send_pcm(a->pcm + i, a->n - i < PIECE ? a->n - i : PIECE);
    if (call_claim(CALL_TALK)) { fault(f, LIVE_BUSY, "I'm in a call"); return give_back(f); }
    pthread_mutex_lock(&mu);
    if ((go = !s.stop)) { s.phase = TALK; s.began = s.active = tls_now_ms(); }
    pthread_mutex_unlock(&mu);
    if (!go || (gen = call_begin(CALL_TALK, CALL_CODEC_PCM, mic_frame, (void *)(intptr_t)s.id)) < 0) {
        call_release(CALL_TALK);
        if (go) fault(f, LIVE_BUSY, "the speaker is taken");
        return give_back(f);
    }
    s.gen = gen;
    core_call(CALL_TALK, CALL_LIVE, a->name, 1);
    if (pthread_create(&t, NULL, owner, NULL)) {
        call_end(gen); core_call(CALL_TALK, CALL_IDLE, a->name, 1); call_release(CALL_TALK);
        fault(f, 503, "no memory"); return give_back(f);
    }
    pthread_detach(t);
    LOGT(LOG_REQUESTS, "direct: live: talking with %s\n", a->name);
    return 0;
}
