/* A fuzz target over all that comes into direct mode from outside: the services' answers, live messages, calendars, tool
 * servers, radio stations and their directory, lists of models, other Echos, what the settings page and other programs send.
 * libFuzzer, ASan, UBSan: `make unit-direct_fuzz`.
 *
 * It is hassmic itself (every file of the PC build), with the network cut off below tls.c and net.c: each connection that
 * the code opens gets the next piece of the input as what the far end sends, so http.c, ws.c, json.c and each parser run
 * as they do on an Echo.  Inputs are text, to be written by hand and kept as seeds (tests/unit/direct_fuzz/):
 *   line 1   a letter, which part (the table `kinds`); a digit, which service or call; a digit, how large the pieces are
 *            in which TLS hands the bytes over
 *   then     what the call itself is given, for those that take something (a tool's name and arguments, a POST's body)
 *   ====     between these, and between connections: a line of its own.  An answer that does not begin with "HTTP/" gets a
 *            200 before it; on a WebSocket each line is a message, or with "RAW" first the bytes are the frames as they are
 *   \001x5   x, 32 << 5 times (0 to 7): longer than there is room for, in an input that stays short
 * What must hold: no read or write out of place, nothing undefined, nothing leaked, no thread that stays, not more memory
 * than an Echo has, and what we write as JSON is JSON.
 *
 * Seven files keep what is wanted here to themselves: PART 1 to 7 are they, each with one function more. */
#include <stddef.h>
#include <stdint.h>
void fuzz_live(int which, const char *text, size_t n);
void fuzz_radio(const char *text, size_t n, int live);     /* TEXT NULL: over the network; LIVE 0: a podcast's file */
void fuzz_radio_ready(void);
void fuzz_catalog(const char *text, size_t n);
void fuzz_later(void);
void fuzz_no_shows(void);
void fuzz_healthy(void);
void fuzz_unspared(void);

#if PART == 1           /* ---------------------------------------------- a live conversation, without the room's sound */
#define _GNU_SOURCE
#include "../../src/hassmic/ws.h"
static int sent(struct ws *w, int op, const void *d, size_t n) { static volatile unsigned sum; (void)w; (void)op; for (size_t i = 0; i < n; i++) sum += ((const uint8_t *)d)[i]; return 0; }
#define ws_send sent
#include "../../src/hassmic/live.c"
#include <unistd.h>

static void kept(const char *q, const char *did, const char *a, int home) { (void)home; (void)!strlen(q); (void)!strlen(a); if (did) (void)!strlen(did); }
void fuzz_live(int which, const char *text, size_t n)
{
    const struct live_ask a = { .service = "", .url = "", .key = "", .model = "m", .voice = "", .hears = "h", .name = "Buddy", .about = "", .place = "" };
    pthread_t t; int ran = 0, was;
    pthread_mutex_lock(&mu);
    s.phase = TALK; s.sv = services[which % 2]; s.kept = kept; s.mic = malloc(MIC_MAX * 2); s.began = s.active = tls_now_ms(); s.ws.fd = -1;
    rate_init(&mic_rate, RATE, s.sv->rate_in); rate_init(&play_rate, s.sv->rate_out, RATE);
    pthread_mutex_unlock(&mu);
    s.sv->hello(&a, ""); s.sv->text("Hello");
    for (size_t at = 0; at < n; ) {
        const char *e = memchr(text + at, '\n', n - at); size_t len = e ? (size_t)(e - text) - at : n - at; char *line = malloc(len + 1); struct json j = { 0 };
        memcpy(line, text + at, len); line[len] = 0; at += len + 1;
        if (!strncmp(line, "play", 4)) { int16_t f[FRAME]; for (int i = atoi(line + 4) % 5000; i > 0 && next_frame(f); i--) ; }
        else if (!json_parse(&j, line, len) && json_type(&j, 0) == J_OBJ) s.sv->event(&j);
        json_free(&j); free(line);
        if (!ran && s.given) ran = !pthread_create(&t, NULL, hands, NULL);
    }
    for (int i = 0; ran && i < 20000; i++) { pthread_mutex_lock(&mu); was = s.given || s.busy; pthread_mutex_unlock(&mu); if (!was || s.stop) break; usleep(500); }
    pthread_mutex_lock(&mu); halt("the input"); pthread_mutex_unlock(&mu);
    if (ran) pthread_join(t, NULL);
    keep();
    pthread_mutex_lock(&mu); reset(); pthread_mutex_unlock(&mu);
}

#elif PART == 2         /* ---------------------------------------------- a radio station */
#include <unistd.h>
#define usleep(us) ((void)(us))             /* (between two lists: nothing is waited for here) */
#include "../../src/hassmic/direct_hls.c"
#undef usleep
#include "../../src/hassmic/direct_player.c"

/* "Name: value" lines, an empty one, then the stream: what it is, what a playlist names, and its frames until there are no more */
void fuzz_radio(const char *text, size_t n, int live)
{
    struct stream *s = calloc(1, sizeof *s); struct player *p = calloc(1, sizeof *p); size_t at = 0; char line[300], *next = malloc(HTTP_URL_MAX);
    s->ring = malloc(RING); pthread_mutex_init(&s->m, NULL); mono_cond(&s->c); atomic_store(&s->refs, 1); s->live = live; s->away = 1; s->piece = -1; snprintf(s->from, sizeof s->from, "https://radio.example/a/list.m3u");
    on_field(s, "", "");
    if (!text) { snprintf(s->url, sizeof s->url, "https://radio.example/a/list.m3u"); fetch_once(s); }
    while (at < n) {
        const char *e = memchr(text + at, '\n', n - at); size_t len = e ? (size_t)(e - text) - at : n - at; char *c;
        snprintf(line, sizeof line, "%.*s", (int)len, text + at); at += len + 1;
        if (!len) break;
        if ((c = strchr(line, ':'))) { *c++ = 0; on_field(s, line, c + strspn(c, " ")); }
    }
    if (text) on_head(s, 200, -1);
    for (size_t k; at < n && n - at < RING / 2; at += k) { k = n - at < 1000 ? n - at : 1000; uint8_t *d = malloc(k); memcpy(d, text + at, k); int over = on_data(s, d, k); free(d); if (over) break; }
    if (!s->decided && s->nfirst) decide(s, 1);
    if (s->decided == K_LIST) list_first(s, next, HTTP_URL_MAX);
    mp3dec_init(&p->mp3); p->open = 1; p->rate = 44100; p->g = 1;
    for (int more = s->kind != K_UNKNOWN; more; ) {
        unsigned frames, ch = 0, rate = 0; size_t k = sizeof p->in - p->n < s->n ? sizeof p->in - p->n : s->n;
        memcpy(p->in + p->n, s->ring + s->head, k); p->n += k; s->head += k; s->n -= k;
        if (!p->n) break;
        size_t used = decode(p, s->kind, &frames, &ch, &rate);
        if (!used) used = p->n < sizeof p->in ? p->n : p->n / 2;
        if (used > p->n) used = p->n;
        memmove(p->in, p->in + used, p->n - used); p->n -= used;
        if (frames) { p->rate = rate; if (s->live) out(p, p->pcm, frames, ch, rate, 0); else out_voice(p, frames, ch, rate, 0); }
    }
    free(p); free(next); stream_free(s);
}
/* A player that has no speaker: every other request plays, the others fail, both at once */
static void *plays(void *arg)
{
    unsigned did = 0; struct tune t; const struct tune_source *of; (void)arg;
    pthread_mutex_lock(&R.lock);
    for (;;) {
        while (!R.want || R.gen == did) pthread_cond_wait(&R.cond, &R.lock);
        did = R.gen; t = R.list[R.at]; of = R.of;
        if (did % 2) { pthread_mutex_unlock(&R.lock); of->began(&t); if (of->left) of->left(&t, 0); pthread_mutex_lock(&R.lock); if (R.gen == did) R.state = PLAYER_PLAYING; } else { R.want = 0; R.state = PLAYER_FAILED; snprintf(R.why, sizeof R.why, "no speaker"); }
        pthread_cond_broadcast(&R.cond);
    }
    return NULL;
}
void fuzz_radio_ready(void) { pthread_t t; if (speed_set(150)) abort(); /* (an episode's sound goes through direct_stretch.c) */ mono_cond(&R.cond); R.src = 0; pthread_create(&t, NULL, plays, NULL); atomic_store(&begun, 1); }

#elif PART == 3         /* ---------------------------------------------- the other Echos: what was taken once is known until its time is over, and there is room for 32 */
#include "../../src/hassmic/direct_peers.c"
/* the time stands still here (NOW), so nothing would be over: forgotten, and the process began long before the seeds were sent */
void fuzz_later(void) { pthread_mutex_lock(&lock); memset(taken, 0, sizeof taken); floor_ = 0; began_ms = limit_now() - 3600000; pthread_mutex_unlock(&lock); }

#elif PART == 4         /* ---------------------------------------------- the project's list of names */
#include "../../src/hassmic/direct_catalog.c"
void fuzz_catalog(const char *text, size_t n)
{
    char *t = malloc(n + 1); struct buf b = { 0 };
    memcpy(t, text, n); t[n] = 0;
    if (!checked(t, n, &b)) { struct json j = { 0 }; if (json_parse(&j, b.p, b.n)) __builtin_trap(); json_free(&j); }
    buf_free(&b); free(t);
}

#elif PART == 5         /* ---------------------------------------------- the shows that were heard */
#include "../../src/hassmic/direct_podcast.c"
void fuzz_no_shows(void) { pthread_mutex_lock(&P.lock); P.n = 0; pthread_mutex_unlock(&P.lock); }

#elif PART == 6         /* ---------------------------------------------- what is known of each service */
#include "../../src/hassmic/direct_health.c"
void fuzz_healthy(void) { ntried = 0; memset(down, 0, sizeof down); memset(voice_gone, 0, sizeof voice_gone); memset(&names_took, 0, sizeof names_took); memset(&health_note, 0, sizeof health_note); }

#elif PART == 7         /* ---------------------------------------------- what a model does not take */
#include "../../src/hassmic/direct_ask.c"
void fuzz_unspared(void) { memset(spare, 0, sizeof spare); }

#else                   /* ---------------------------------------------- the target */
#include "../../src/hassmic/proto_direct.c"
#include <fcntl.h>
#include <netdb.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include "../../src/hassmic/net.h"
#include "../../src/hassmic/tls.h"
#include "../../src/hassmic/direct_calendar.h"
#include "../../src/hassmic/direct_phone.h"
#include "../../src/hassmic/direct_serve.h"
#include "../../src/hassmic/direct_spoken.h"
#include "../../src/hassmic/trust.h"

#define NOW 1798300000                      /* 2026-12-26, whatever the clock says: seeds have dates in them */
#define PIECES 24

static void bad(const char *what, const struct buf *b) { fprintf(stderr, "fuzz: %s is not JSON: %.*s\n", what, (int)b->n, b->p ? b->p : ""); abort(); }
/* what we wrote is JSON, with BEFORE and AFTER around it, unless memory ran out; freed */
static void is_json(const char *what, struct buf *b, const char *before, const char *after)
{
    struct buf t = { 0 }; struct json j = { 0 };
    puts_(&t, before); if (b->p) put(&t, b->p, b->n);
    puts_(&t, after);
    if (!b->bad && !t.bad && json_parse(&j, t.p, t.n)) bad(what, &t);
    json_free(&j); buf_free(&t); buf_free(b);
}

/* ---------------------------------------------------------------- the far end */

static pthread_mutex_t net = PTHREAD_MUTEX_INITIALIZER;
static struct { const char *p; size_t n; } piece[PIECES]; static int npieces, next_piece;       /* net */
static int far[PIECES], nfar;               /* net: the other ends, open until the input is done */
static size_t grain; static int sealed;     /* bytes a tls_read gives at most, 0 all; the answers are another Echo's */

static void hex(struct buf *b, const char *p, size_t n)     /* as another Echo seals it; the seal always fits here */
{
    static unsigned nonce; char h[3]; unsigned v = __atomic_add_fetch(&nonce, 1, __ATOMIC_RELAXED);
    for (int i = 0; i < 40; i++) { snprintf(h, sizeof h, "%02x", i < 4 ? v >> 8 * i & 255 : 0); puts_(b, h); }
    for (size_t i = 0; i < n; i++) { snprintf(h, sizeof h, "%02x", (unsigned char)p[i]); puts_(b, h); }
}
static void frames(struct buf *b, const char *p, size_t n)
{
    puts_(b, "HTTP/1.1 101 Switching Protocols\r\nSec-WebSocket-Accept: AAAAAAAAAAAAAAAAAAAAAAAAAAA=\r\n\r\n");
    if (n >= 3 && !memcmp(p, "RAW", 3)) { put(b, p + 3, n - 3); return; }
    for (size_t at = 0; at < n; ) {
        const char *e = memchr(p + at, '\n', n - at); size_t len = e ? (size_t)(e - p) - at : n - at;
        uint8_t h[4] = { 0x81, len < 126 ? (uint8_t)len : 126, (uint8_t)(len >> 8), (uint8_t)len };
        put(b, h, len < 126 ? 2 : 4); put(b, p + at, len); at += len + 1;
    }
}
/* A connection to the next piece of the input, -1: there is none left */
static int arrive(int ws)
{
    struct buf b = { 0 }; int sv[2], big = 1 << 20;
    pthread_mutex_lock(&net);
    if (next_piece == npieces || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) { pthread_mutex_unlock(&net); return -1; }
    const char *p = piece[next_piece].p; size_t n = piece[next_piece++].n;
    if (ws) frames(&b, p, n);
    else {
        if (n < 5 || memcmp(p, "HTTP/", 5)) puts_(&b, n > 4 && (!memcmp(p, "data", 4) || !memcmp(p, "even", 4)) ? "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\n" : "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n");
        if (sealed) hex(&b, p, n); else put(&b, p, n);
    }
    setsockopt(sv[1], SOL_SOCKET, SO_SNDBUF, &big, sizeof big);
    (void)!send(sv[1], b.p, b.n, MSG_DONTWAIT | MSG_NOSIGNAL); shutdown(sv[1], SHUT_WR);
    far[nfar++] = sv[1];
    pthread_mutex_unlock(&net);
    buf_free(&b);
    return sv[0];
}

/* in the place of the real ones (the linker's --wrap) */
struct tls { int fd; };
int __wrap_net_first(const struct addrinfo *l, const struct net_try *t, char *why, size_t cap) { (void)l; (void)t; int fd = arrive(0); if (fd < 0) snprintf(why, cap, "nobody there"); return fd; }
int __wrap_net_connect(const char *h, const char *p, int s) { (void)h; (void)p; (void)s; return arrive(1); }
int __real_getaddrinfo(const char *h, const char *p, const struct addrinfo *hints, struct addrinfo **out);
int __wrap_getaddrinfo(const char *h, const char *p, const struct addrinfo *hints, struct addrinfo **out) { struct addrinfo a = *hints; (void)h; (void)p; a.ai_flags = AI_NUMERICHOST; return __real_getaddrinfo("192.0.2.1", "443", &a, out); }
int __wrap_getnameinfo(const struct sockaddr *a, socklen_t n, char *h, socklen_t hn, char *s, socklen_t sn, int f) { (void)a; (void)n; (void)h; (void)hn; (void)s; (void)sn; (void)f; return EAI_NONAME; }
struct tls *__wrap_tls_open(int fd, const char *h, int v, long long until, const volatile int *stop, char *err, size_t cap) { (void)h; (void)v; (void)until; (void)stop; (void)err; (void)cap; struct tls *t = malloc(sizeof *t); t->fd = fd; return t; }
ssize_t __wrap_tls_read(struct tls *t, void *b, size_t n, int ms) { (void)ms; ssize_t r = recv(t->fd, b, grain && grain < n ? grain : n, MSG_DONTWAIT); return r < 0 ? 0 : r; }
ssize_t __wrap_tls_write(struct tls *t, const void *b, size_t n, int ms) { static volatile unsigned sum; (void)t; (void)ms; for (size_t i = 0; i < n; i++) sum += ((const uint8_t *)b)[i]; return (ssize_t)n; }
const char *__wrap_tls_error(struct tls *t) { (void)t; return ""; }
const char *__wrap_tls_version(struct tls *t) { (void)t; return "TLSv1.3"; }
int __wrap_tls_closed_clean(struct tls *t) { (void)t; return 1; }
void __wrap_tls_free(struct tls *t) { free(t); }
void __wrap_sha1(const void *d, size_t n, uint8_t out[20]) { (void)d; (void)n; memset(out, 0, 20); }      /* (only a WebSocket's greeting) */
int __wrap_crypto_aead_unlock(uint8_t *out, const uint8_t mac[16], const uint8_t key[32], const uint8_t nonce[24], const uint8_t *ad, size_t adn, const uint8_t *in, size_t n) { (void)mac; (void)key; (void)nonce; (void)ad; (void)adn; memcpy(out, in, n); return 0; }
int __wrap_arb_derive(const char *label, unsigned char out[32]) { (void)label; memset(out, 7, 32); return 0; }
int __wrap_arb_member(const char *node, unsigned char id[8], unsigned *ip) { (void)node; memset(id, 1, 8); *ip = 0x010200c0; return 0; }
size_t __wrap_arb_members_json(char *out, size_t cap) { return (size_t)snprintf(out, cap, "%s", sealed ? "[{\"node\":\"echo-a\"},{\"node\":\"echo-b\"}]" : "[]"); }
int __wrap_clock_synced(void) { return 1; }
time_t __wrap_time(time_t *t) { if (t) *t = NOW; return NOW; }
void __wrap_a2dp_pair(int on) { (void)on; }
int __wrap_a2dp_pairing(void) { return 1; }

/* the threads that the code starts for something: all of them are over before the next input */
static atomic_int threads; static int counts;
struct began { void *(*run)(void *); void *arg; };
static void *begin_thread(void *arg) { struct began b = *(struct began *)arg; free(arg); void *r = b.run(b.arg); atomic_fetch_sub(&threads, 1); return r; }
int __real_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*run)(void *), void *arg);
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*run)(void *), void *arg)
{
    if (!counts) return __real_pthread_create(t, a, run, arg);
    struct began *b = malloc(sizeof *b); *b = (struct began){ run, arg };
    atomic_fetch_add(&threads, 1);
    int rc = __real_pthread_create(t, NULL, begin_thread, b);        /* (a small stack of its own is too small for ASan) */
    if (!rc && a) { int how; pthread_attr_getdetachstate(a, &how); if (how == PTHREAD_CREATE_DETACHED) pthread_detach(*t); }
    if (rc) { free(b); atomic_fetch_sub(&threads, 1); }
    return rc;
}
static void settle(void)
{
    for (int i = 0; atomic_load(&threads); i++) { if (i > 400000) { fprintf(stderr, "fuzz: a thread does not end\n"); abort(); } usleep(50); }
}

/* ---------------------------------------------------------------- what is asked */

static const volatile int never;
static struct limit soon(void) { return (struct limit){ &never, limit_now() + 5000 }; }
static const char settings[] =
    "{\"version\":1,\"listen\":{\"api\":\"openai\"},\"speak\":{\"api\":\"openai\"},\"place\":\"Springfield\",\"routes\":["
    "{\"title\":\"A\",\"names\":[\"a\"],\"api\":\"openai\",\"url\":\"https://api.openai.com/v1\",\"model\":\"m-1\",\"live\":{\"on\":true,\"service\":\"openai\"}},"
    "{\"title\":\"B\",\"names\":[\"b\"],\"api\":\"anthropic\",\"model\":\"m-1\"},"
    "{\"title\":\"C\",\"names\":[\"c\"],\"api\":\"openai\",\"url\":\"https://generativelanguage.googleapis.com/v1beta/openai\",\"model\":\"m-1\",\"live\":{\"on\":true,\"service\":\"gemini\"}},"
    "{\"title\":\"D\",\"names\":[\"d\"],\"api\":\"openai\",\"url\":\"https://ai.example/v1\",\"model\":\"m-1\"}],"
    "\"keys\":[{\"url\":\"https://api.openai.com/v1\",\"key\":\"invented-key-1\"},{\"url\":\"https://api.anthropic.com/v1\",\"key\":\"invented-key-2\"},{\"url\":\"https://generativelanguage.googleapis.com/v1beta/openai\",\"key\":\"invented-key-3\"}],"
    "\"connections\":[]}\n";
static char token[SERVE_TOKEN];
static void write_settings(void) { char p[300]; state_path(p, sizeof p, "direct.json"); FILE *f = fopen(p, "w"); if (!f) abort(); fputs(settings, f); fclose(f); }
static int route_no(int n) { int i = 0; JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) if (i++ == n) return r; abort(); }
static int heard(void *arg, const void *pcm, size_t n) { (void)arg; static volatile unsigned sum; for (size_t i = 0; i < n; i++) sum += ((const uint8_t *)pcm)[i]; return 0; }

/* ARG: the first piece, NUL at its end.  WHICH: the digit; 8 and 9: the answer is said while it is written, to a user who cuts its voice off at once
 * (nothing plays here, so one who listens would wait for ever) */
static void k_think(int which, char *arg)
{
    struct buf did = { 0 }; enum trouble why; (void)arg;
    question_end = limit_now() + 100000; stop_run = 0;
    for (int i = 0; i < 3 && next_piece < npieces; i++) {                 /* one question after the other: what was said and done goes along */
        struct telling w = { .run = run_gen + 1 }; const int r = route_no((which + i * (which / 4)) % 4);
        struct goes_live live; char *a = ask_think(r, 0, "What time is it?", FOR_TURN, &did, which < 8 ? NULL : &w, which % 2 ? NULL : &live, &why);
        if (which >= 8) { char *h; tell_end(&w, a, "Sorry.", 0, &h); free(h); }
        if (a) { spoke("What time is it?", did.bad ? NULL : did.p, a, at_home(r)); usage_add(a, 1, 0); }
        is_json("what was done", &did, "[", "]"); free(a);
    }
    question_end = 0;
}
static void k_hear(int which, char *arg)
{
    static const int16_t pcm[1600]; char text[2048]; (void)arg; stop_run = 0;
    transcribe(route_no(which % 4), pcm, 1600, text, sizeof text);
}
static void k_speak(int which, char *arg)
{
    char url[256]; struct fault f; int o = route_no(which % 4); (void)arg;
    const struct speech_way *way = speech_of(o)->way;
    const struct speech_ask a = { .base = service_url(&conf, o, url, sizeof url), .key = "invented-key-1", .model = "m-1", .voice = which & 4 ? "v" : "", .connect_s = 2, .silent_s = 2, .stop = &never };
    void *line = way->open ? way->open(&a) : NULL;
    way->say(line, &a, "Good morning.", heard, NULL, &f);
    if (line) way->drop(line);
}
static void k_live(int which, char *arg) { fuzz_live(which, arg, strlen(arg)); }
static void k_ready(int which, char *arg)   /* the greeting of a live conversation, over the WebSocket */
{
    struct fault f; char url[256]; (void)arg;
    live_try(&(struct live_ask){ .service = which % 2 ? "openai" : "gemini", .url = service_url(&conf, route_no(which % 2 ? 0 : 2), url, sizeof url), .key = "invented-key-1", .model = "m-1", .voice = "", .hears = "h", .name = "Buddy", .about = "", .place = "" }, &f);
}
static void k_mcp(int which, char *arg)     /* ARG: a tool's arguments */
{
    static const char with[] = "{\"connections\":[{\"title\":\"House\",\"url\":\"https://tools.example/mcp\",\"key\":\"invented-key-4\",\"off\":[\"secret\"]}]}";
    struct json c = { 0 }, l = { 0 }, a = { 0 }; struct buf b = { 0 }, all = { 0 }; char name[200]; const struct limit s = soon(); int n = 0;
    json_parse(&c, with, strlen(with));
    mcp_try(&c, 0); settle();
    mcp_status(&c, &b); is_json("mcp_status", &b, "", "");
    mcp_about(&b, &never); buf_free(&b);
    puts_(&all, "[{\"name\":\"-\"}"); struct mcp_lent *lent = mcp_list(&all, which % 5); puts_(&all, "]");
    if (json_parse(&l, all.p, all.n)) bad("mcp_list", &all);
    if (json_parse(&a, arg, strlen(arg)) || json_type(&a, 0) != J_OBJ) { json_free(&a); json_parse(&a, "{}", 2); }
    JSON_EACH(&l, 0, t) if (n++ < 5) {
        int f = json_get(&l, t, "function"); json_str(&l, json_get(&l, f < 0 ? t : f, "name"), name, sizeof name);
        mcp_run(name, NULL, &(struct tool_call){ .j = &a, .lent = lent, .l = &s, .b = &b }); is_json("a tool's answer", &b, "", "");
    }
    free(lent); settle(); mcp_fresh(&(struct json){ 0 }); settle();
    json_free(&c); json_free(&l); json_free(&a); buf_free(&all);
}
static void k_calendar(int which, char *arg)        /* ARG: the tool's arguments */
{
    char why[300]; struct json a = { 0 }; struct buf b = { 0 }; const struct limit s = soon(); (void)which;
    calendar_add("{\"title\":\"Home\",\"url\":\"webcal://calendar.example/a.ics\"}", why, sizeof why);
    if (json_parse(&a, arg, strlen(arg)) || json_type(&a, 0) != J_OBJ) { json_free(&a); json_parse(&a, "{\"days\":60}", 11); }
    calendar_tool(&(struct tool_call){ .j = &a, .l = &s, .b = &b }); is_json("the calendar", &b, "", "");
    calendars_put(&b); is_json("the calendars", &b, "", "");
    json_free(&a); calendar_remove("Home");
}
static void k_models(int which, char *arg)
{
    char url[256], name[100]; struct buf b = { 0 }; int o = route_no(which % 4); (void)arg;
    service_url(&conf, o, url, sizeof url);
    models_want(url, ai_of(o)->list, "invented-key-1", 1); settle();
    models_put(&b, url); is_json("the models", &b, "", "");
    for (int i = 0; i < 40 && model_like(url, which & 4 ? "m-1" : "large-2.5-fast", which & 4 ? DOES_THINK : DOES_LIVE, i, name, sizeof name); i++) ;
}
static void k_catalog(int which, char *arg) { (void)which; fuzz_catalog(arg, strlen(arg)); }
static void k_tool(int which, char *arg)    /* ARG: a tool's name, a new line, its arguments */
{
    char *args = strchr(arg, '\n'); struct json a = { 0 }; struct buf b = { 0 }, did = { 0 }; const struct limit s = soon();
    if (!args) return;
    *args++ = 0;
    if (!json_parse(&a, args, strlen(args)) && json_type(&a, 0) == J_OBJ) {
        struct tool_call c = { .j = &a, .home = which & 4, .place = "Springfield", .l = &s, .b = &b };
        if (which % 2) { c.after = !!(which & 2); tools_run_asked(arg, &c); } else tools_run(arg, FOR_TURN | FOR_LIVE | FOR_PROGRAM | FOR_LEARNING, which & 2 ? &(struct outside){ .any = 1 } : NULL, &c);
        tools_did(&did, arg, &c, b.p);
        if (b.p) is_json("a tool", &b, "", "");
        is_json("tools_did", &did, "[", "]");
    }
    json_free(&a);
}
static void k_post(int which, char *arg)    /* ARG: a body, as web.c hands it on */
{
    char err[300], p[300]; struct buf b = { 0 };
    switch (which) {
    case 0: case 1:
        if (!direct_take(arg, err, sizeof err)) {
            state_path(p, sizeof p, "direct.json"); FILE *f = fopen(p, "r"); char t[4096]; size_t n;
            while (f && (n = fread(t, 1, sizeof t, f))) put(&b, t, n);
            if (f) fclose(f);
            is_json("the settings", &b, "", "");
            direct_status(&b); is_json("the page's", &b, "", "");
            free(direct_give());
        }
        settle(); write_settings(); mcp_fresh(&(struct json){ 0 });
        break;
    case 2: plans_page(arg, err, sizeof err); plans_items(&b); is_json("the timers", &b, "", ""); break;
    case 3: calendar_add(arg, err, sizeof err); calendars_put(&b); is_json("the calendars", &b, "", ""); break;
    case 4: phone_save(arg, err, sizeof err); phone_try(0); settle(); phone_status(&b); is_json("the phone", &b, "", ""); break;
    case 5: for (char *l; (l = strsep(&arg, "\n")); settle()) radio_page_do(l, err, sizeof err);
        radio_page(&b); is_json("the radio", &b, "", ""); break;
    default: {
        char *v = strsep(&arg, "\n"), *m = strsep(&arg, "\n"), *n = strsep(&arg, "\n"); int proof = v && !strncmp(v, "Echo ", 5);      /* the headers, then the body.  "Echo ...": a program that proves a key in place of the token */
        serve_answer(&(struct served){ .token = proof ? "" : token, .proof = proof ? v + 5 : "", .version = proof ? "" : v, .method = m ? m : "", .name = n ? n : "", .body = arg ? arg : "" }, &b);
        if (b.p) is_json("an answer to a program", &b, "", ""); }
    }
    buf_free(&b);
}
static void k_voice(int which, char *arg)   /* ARG: an answer as an AI writes it, on its way to a voice */
{
    struct buf b = { 0 }; spoken(&b, arg);
    for (size_t at = 0, k; at < b.n; at += k) { size_t most = 4 + (size_t)which * 30; k = spoken_piece(b.p + at, most); if (!k || k > most || k > b.n - at) bad("a piece", &b); }
    if (b.n && spoken_words(b.p, b.n / 2) > b.n / 2) bad("words", &b);
    if (spoken_so_far(&b, arg) > b.n) bad("what is sure", &b);
    buf_free(&b);
}
static void k_radio(int which, char *arg) { (void)arg; fuzz_radio(NULL, 0, which % 2); }
static void k_peer_asks(int which, char *arg)
{
    struct buf body = { 0 }, out = { 0 }; (void)which;
    hex(&body, arg, strlen(arg));
    peers_answer(body.p, &out, direct_take); settle();
    buf_free(&body); buf_free(&out);
    write_settings();
}
static void k_peer_answers(int which, char *arg)
{
    struct buf b = { 0 }; const struct limit s = soon(); struct json a = { 0 }; struct peers near; struct tool_call c = { .j = &a, .home = which & 1, .l = &s, .b = &b };
    sealed = 1;
    if (json_parse(&a, arg, strlen(arg)) || json_type(&a, 0) != J_OBJ) { json_free(&a); json_parse(&a, "{}", 2); }
    if (which % 3 == 0) { peers_fresh(1); settle(); peers_names(&b); is_json("the rooms", &b, "[", "]"); }
    else if (which % 3 == 1) {
        if (which > 5) { puts_(&b, "{\"here\":{}"); peers_tool_all("list_timers", &c); puts_(&b, "}"); }
        else peers_tool("echo-a", "list_timers", which > 2 ? PEERS_SPEAK : 0, &c);
        is_json("a tool there", &b, "", "");
    }
    else { peers_say(NULL, "Dinner is ready", &c); is_json("who was told", &b, "", ""); peers_heard(&near); peers_turn(&(struct peers){ 1, { "echo-a" } }, "Who?", "{}", "Me", which & 1); }
    settle(); json_free(&a); sealed = 0;
}
static void k_json(int which, char *arg) { (void)which; (void)arg; }        /* (NULs are part of it: LLVMFuzzerTestOneInput) */
static void whole_json(const char *d, size_t n)
{
    char *t = malloc(n ? n : 1), out[40]; struct json j = { 0 };        /* (nothing behind its last byte) */
    memcpy(t, d, n);
    if (!json_parse(&j, t, n)) for (int i = 0; i < j.n; i++) {
        json_str(&j, i, out, sizeof out); json_lines(&j, i, out, 5); json_int(&j, i, 0); json_num(&j, i, 0); json_bool(&j, i, 0); json_streq(&j, i, "a"); json_get(&j, i, "a"); json_len(&j, i);
        char *s = wire_string(&j, i), *r = wire_text(&j, i); struct buf b = { 0 };
        if (s) { put_json(&b, s); is_json("a string", &b, "", ""); }
        free(s); free(r);
    }
    json_free(&j); free(t);
}

/* takes: the first piece is for the call, not for a connection */
static const struct { char letter; int takes; void (*run)(int which, char *arg); } kinds[] = {
    { 'A', 0, k_think }, { 'H', 0, k_hear }, { 'S', 0, k_speak }, { 'L', 1, k_live }, { 'W', 0, k_ready }, { 'M', 1, k_mcp }, { 'C', 1, k_calendar }, { 'D', 0, k_models },
    { 'K', 1, k_catalog }, { 'R', 0, k_radio }, { 'T', 1, k_tool }, { 'P', 1, k_post }, { 'E', 1, k_peer_asks }, { 'F', 1, k_peer_answers }, { 'J', 1, k_json }, { 'V', 1, k_voice },
};

/* ---------------------------------------------------------------- */

static void nothing(void) { }
static int no_name(const char *text, struct buf *pcm) { (void)text; (void)pcm; return -1; }
static int not_first(const struct buf *pcm) { (void)pcm; return -1; }
int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    static char dir[] = "/dev/shm/direct_fuzz-XXXXXX"; (void)argc; (void)argv;
    if (!mkdtemp(dir)) abort();             /* (memory: a write to a disk is waited for) */
    setenv("HASSMIC_STATE", dir, 1); setenv("TZ", "America/Toronto", 1); setenv("HASSMIC_DIRECT_PATIENCE", "100", 1);
    write_settings();
    direct_runs(); core_name = "Echo";
    if (serve_switch(1, token)) abort();
    tools_start(&(struct tool_hooks){ { nothing, no_name, not_first }, speech_choice, services_tell });
    fuzz_radio_ready(); fuzz_later();
    usleep(300000);                         /* (the timers' list is read by its thread) */
    counts = 1;
    return 0;
}

static void forget_all(void)
{
    wire_rest();
    while (nfar) close(far[--nfar]);
    talk_forget(); direct_unlearn();
    fuzz_healthy(); fuzz_unspared();
    plans_cancel(0); notes_forget(0); plans_ring(0, NULL); past_forget(); fuzz_no_shows();
    for (int i = 0; i < 2; i++) { struct shared *s = i ? &shared_notes : &shared_lists; shared_open(s); if (s->n) { s->n = 0; shared_keep(s); } shared_close(s); }
    for (struct trust t; trust_get(0, &t) && !trust_drop(t.at); ) { }
    { char e[200]; if (phone_set()) phone_save("{\"phone\":\"\"}", e, sizeof e); }
    while (calendars()) { struct buf b = { 0 }; struct json j = { 0 }; char t[300]; calendars_put(&b); if (json_parse(&j, b.p, b.n) || !json_str(&j, json_get(&j, json_first(&j, 0), "title"), t, sizeof t) || calendar_remove(t)) abort(); json_free(&j); buf_free(&b); }
    for (int n; ; ) { char w[600]; enum item_kind k; int home; if (!(n = plans_next(w, sizeof w, &k, &home))) break; plans_said(n, 1); }       /* what somebody had said here */
}
/* D with what is to be repeated written out, in memory as large as that */
static char *longer(const char *d, size_t n, size_t *len)
{
    char *o = NULL;
    for (int go = 0; go < 2; go++) {
        size_t k = 0;
        for (size_t i = 0; i < n; i++) {
            size_t times = d[i] == 1 && i + 2 < n && d[i + 2] >= '0' && d[i + 2] <= '7' && k < 200000 ? (size_t)32 << (d[i + 2] - '0') : 0;
            if (go) memset(o + k, times ? d[i + 1] : d[i], times ? times : 1);
            k += times ? times : 1; i += times ? 2 : 0;
        }
        if (!go && !(o = malloc(k))) abort();
        *len = k;
    }
    return o;
}
static int one_input(const uint8_t *data, size_t size)
{
    static const size_t grains[] = { 0, 1, 7, 100, 1000 };
    const char *d = (const char *)data; size_t k = 0, at; char *arg = NULL, *all;
    if (size < 4 || d[3] != '\n' || d[1] < '0' || d[1] > '9') return -1;
    while (k < sizeof kinds / sizeof *kinds && kinds[k].letter != d[0]) k++;
    if (k == sizeof kinds / sizeof *kinds) return -1;
    grain = grains[(uint8_t)d[2] % 5];
    if (d[0] == 'R' && (d[1] == '0' || d[1] == '2')) { fuzz_radio(d + 4, size - 4, d[1] == '0'); return 0; }          /* (likewise) */
    if (d[0] == 'J') { whole_json(d + 4, size - 4); return 0; }
    d = all = longer(d, size, &size); npieces = next_piece = 0; at = 4;
    for (int first = kinds[k].takes; ; first = 0) {
        const char *e = memmem(d + at, size - at, "\n====\n", 6); size_t n = e ? (size_t)(e - d) - at : size - at;
        if (first) { arg = malloc(n + 1); memcpy(arg, d + at, n); arg[n] = 0; }
        else { piece[npieces].p = d + at; piece[npieces++].n = n; }
        if (!e || npieces == PIECES) break;
        at += n + 6;
    }
    if (conf_load()) abort();
    kinds[k].run(d[1] - '0', arg ? arg : (char[]){ "" });
    settle(); fuzz_later(); forget_all(); conf_free(); free(arg); free(all);
    return 0;
}
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    struct rusage u; int rc = one_input(data, size);
    if (!getrusage(RUSAGE_SELF, &u) && u.ru_maxrss > 400 * 1024) { fprintf(stderr, "fuzz: it took %ld MB\n", u.ru_maxrss / 1024); abort(); }     /* (libFuzzer looks once a second: Makefile, FUZZ_MEM) */
    return rc;
}
#endif
