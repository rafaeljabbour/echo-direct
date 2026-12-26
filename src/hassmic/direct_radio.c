/* Internet radio in direct mode: "play some jazz radio", "play CBC Radio One".  No account, no computer.
 *
 * Stations come from Radio Browser (api.radio-browser.info), a free directory that volunteers run on several servers.
 * It gets the words searched for, a country to look in first, and which station was started (it counts how often each
 * is, which is what its order by popularity is made of).  The station itself sees the Echo's address, as any listener's.
 *
 * What plays: MP3, decoded by the minimp3 that plays Home Assistant's media (proto_esphome.c), and AAC in ADTS frames,
 * by the firmware's FFmpeg where it is there (a2dp_codecs.c).  Not HLS (a playlist of short files), Ogg, FLAC, video.
 *
 * Threads: the player sleeps until a station is wanted; while one plays, a thread of its own fetches it into a bounded
 * ring.  Stopped, there is no connection and nothing runs.  A station is live: a pause ends the connection, and going on
 * connects again.
 *
 * R.lock is a leaf: neither core_lock nor another music source's lock is taken under it (stop() comes with core_lock
 * held).  All that comes from the network is a stranger's: lengths checked, buffers bounded, no address in the home. */
#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "a2dp_codec.h"
#include "audio.h"
#include "call.h"
#include "clock.h"
#include "core.h"
#include "direct_radio.h"
#include "duck.h"
#include "http.h"
#include "logread.h"
#include "musiclight.h"
#include "resample.h"
#include "settings.h"
#include "statefile.h"
#include "../third_party/minimp3.h"

#define AGENT "hassmic"                     /* (they ask for the app's name; nothing about whose Echo it is) */
#define LIST_MAX 12                         /* stations a search keeps: "next" goes through them */
#define FAVS_MAX 30
#define RING (256 * 1024)                   /* 16 s at 128 kbit/s: what a server sends ahead */
#define TRY_MAX 4                           /* stations tried for one request, when one does not play */
#define NOTHING_AFTER (128 * 1024)          /* so much of a stream without a sound in it is not one */
#define RESUME_MS (30 * 60 * 1000)          /* the button goes on with it so long after a stop */

struct station { char id[40], name[120], own[60], url[600], cc[3], codec[8]; int kbps; };     /* own: a favourite's name by its owner */

enum { OFF, TUNING, PLAYING, AGAIN, PAUSED, FAILED };        /* AGAIN: it dropped, connecting again */
static const char *const states[] = { "off", "tuning", "playing", "reconnecting", "paused", "failed" };

static struct {
    pthread_mutex_t lock; pthread_cond_t cond;              /* cond: want or gen changed, or the state */
    int want, state, src;
    unsigned gen;                                           /* a request, a stop: what the player does is for the one it began with */
    struct station list[LIST_MAX]; int n, at, dir, tries;
    long long paused_at; int after_call, ask_call;          /* after_call: a call paused it; ask_call: the player looks whether that is over */
    char why[160];                                          /* FAILED: what the page and the AI are told */
    struct station fav[FAVS_MAX], last; int nfav;
    struct { struct station s[LIST_MAX]; int n, busy, seq; char words[80], why[160]; } page;       /* the page's search */
} R = { .lock = PTHREAD_MUTEX_INITIALIZER, .src = -1 };
static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;      /* before R.lock */
static atomic_int fetchers, begun;

static long long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static void cond_mono(pthread_cond_t *c) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(c, &a); pthread_condattr_destroy(&a); }
static void wait_ms(pthread_cond_t *c, pthread_mutex_t *m, int ms)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += ms / 1000; t.tv_nsec += ms % 1000 * 1000000L; if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
    pthread_cond_timedwait(c, m, &t);
}
static const char *test_directory(void) { const char *e = getenv("HASSMIC_RADIO_DIRECTORY"); return e && *e ? e : NULL; }     /* tests/fake_direct_radio.py: servers on this machine */

/* ---------------------------------------------------------------- the stream: one station, fetched into a ring */

enum { K_UNKNOWN, K_MP3, K_AAC, K_LIST };
struct stream {
    atomic_int refs; volatile int stop;
    pthread_mutex_t m; pthread_cond_t c;
    uint8_t *ring; size_t head, n;          /* m */
    int kind, over, dropped, sound;         /* m.  over: nothing more comes, WHY says why; dropped: between two connections; sound: the player heard some */
    char why[160];
    char url[HTTP_URL_MAX], from[HTTP_URL_MAX];
    /* the fetcher's own, of the answer that runs */
    int status, type, metaint, until_meta, meta, bad; long long got;
    uint8_t first[4096]; size_t nfirst; int decided;
    struct buf list;
};

static void stream_free(struct stream *s)
{
    if (atomic_fetch_sub(&s->refs, 1) != 1) return;
    pthread_mutex_destroy(&s->m); pthread_cond_destroy(&s->c); buf_free(&s->list); free(s->ring); free(s);
}

static int mp3_header(const uint8_t *p) { return p[0] == 0xff && (p[1] & 0xe6) == 0xe2 && (p[1] & 0x18) != 8 && p[2] >> 4 != 15 && p[2] >> 4 && (p[2] & 12) != 12; }
static size_t adts_len(const uint8_t *p)    /* a whole ADTS frame's length by its header (7 bytes), 0: none */
{
    if (p[0] != 0xff || (p[1] & 0xf6) != 0xf0 || ((p[2] >> 2) & 15) > 12) return 0;
    size_t l = (size_t)(p[3] & 3) << 11 | (size_t)p[4] << 3 | p[5] >> 5;
    return l > 7 ? l : 0;
}
static int looks_like(const uint8_t *p, size_t n)       /* by its first bytes, K_UNKNOWN: they say nothing */
{
    size_t i = 0; while (i < n && isspace(p[i])) i++;
    const char *t = (const char *)p + i; size_t left = n - i;
    if (left > 3 && !memcmp(t, "\xef\xbb\xbf", 3)) t += 3, left -= 3;
    if ((left > 7 && (!strncasecmp(t, "#EXTM3U", 7) || !strncasecmp(t, "http://", 7))) || (left > 8 && !strncasecmp(t, "https://", 8)) || (left > 10 && !strncasecmp(t, "[playlist]", 10))) return K_LIST;
    if (n > 3 && !memcmp(p, "ID3", 3)) return K_MP3;
    for (i = 0; i + 8 < n; i++) {
        size_t l = adts_len(p + i);
        if (l && i + l + 1 < n && p[i + l] == 0xff && (p[i + l + 1] & 0xf6) == 0xf0) return K_AAC;
        if (mp3_header(p + i)) {            /* (layer III: the next frame begins where this one's length says) */
            static const short r1[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 }, r2[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };
            static const int hz[] = { 44100, 48000, 32000 }; int v1 = (p[i + 1] & 0x18) == 0x18, mpeg25 = !(p[i + 1] & 0x10);
            l = (size_t)((v1 ? 144000 * r1[p[i + 2] >> 4] : 72000 * r2[p[i + 2] >> 4]) / (hz[p[i + 2] >> 2 & 3] >> (v1 ? 0 : mpeg25 ? 2 : 1))) + (p[i + 2] >> 1 & 1);
            if (i + l + 2 < n && mp3_header(p + i + l) && (p[i + l + 1] | 1) == (p[i + 1] | 1)) return K_MP3;
        }
    }
    return K_UNKNOWN;
}

static void on_field(void *arg, const char *name, const char *v)
{
    struct stream *s = arg;
    if (!*name) { s->type = K_UNKNOWN; s->metaint = 0; s->bad = 0; return; }
    if (!strcasecmp(name, "icy-metaint")) { int n = atoi(v); s->metaint = n > 0 && n < 1 << 24 ? n : 0; }
    if (strcasecmp(name, "content-type")) return;
    if (strcasestr(v, "mpegurl") || strcasestr(v, "scpls") || strcasestr(v, "pls+xml")) s->type = K_LIST;
    else if (strcasestr(v, "aac")) s->type = K_AAC;
    else if (!strncasecmp(v, "audio/mpeg", 10) || !strncasecmp(v, "audio/mp3", 9)) s->type = K_MP3;
    else if (!strncasecmp(v, "video/", 6) || strcasestr(v, "ogg") || strcasestr(v, "flac") || strcasestr(v, "opus") || !strncasecmp(v, "text/html", 9)) s->bad = 1;
}
static int on_head(void *arg, int status, long long length)
{
    struct stream *s = arg; (void)length;
    s->status = status; s->until_meta = s->metaint; s->meta = 0; s->nfirst = 0; s->decided = K_UNKNOWN; s->list.n = 0;
    return status != 200;
}
static int ring_put(struct stream *s, const uint8_t *p, size_t n)      /* waits while it is full; nonzero: the player went */
{
    pthread_mutex_lock(&s->m);
    while (n && !s->stop) {
        size_t room = RING - s->n, at = (s->head + s->n) % RING, k = room < n ? room : n;
        if (!k) { wait_ms(&s->c, &s->m, 200); continue; }
        if (k > RING - at) k = RING - at;
        memcpy(s->ring + at, p, k); s->n += k; s->got += (long long)k; p += k; n -= k;
        pthread_cond_broadcast(&s->c);
    }
    pthread_mutex_unlock(&s->m);
    return s->stop;
}
static int decide(struct stream *s)         /* what the first bytes are; nonzero: nothing for us */
{
    int k = looks_like(s->first, s->nfirst), had = s->kind;
    if (!k) k = s->type;
    if (k == K_LIST) { s->decided = k; put(&s->list, s->first, s->nfirst); return 0; }
    if (!k || (s->bad && !looks_like(s->first, s->nfirst)) || (k == K_AAC && !aac_stream_usable()) || (had && had != k)) { s->bad = 1; return 1; }
    s->decided = k;
    pthread_mutex_lock(&s->m); s->kind = k; s->dropped = 0; pthread_mutex_unlock(&s->m);
    return ring_put(s, s->first, s->nfirst);
}
static int audio(struct stream *s, const uint8_t *p, size_t n)
{
    if (s->decided == K_LIST) { put(&s->list, p, n); return s->list.n > 16384 || s->list.bad; }
    if (s->decided) return ring_put(s, p, n);
    size_t k = sizeof s->first - s->nfirst; if (k > n) k = n;
    memcpy(s->first + s->nfirst, p, k); s->nfirst += k;
    return s->nfirst < sizeof s->first ? 0 : decide(s) ? 1 : n > k ? audio(s, p + k, n - k) : 0;
}
/* The titles some servers put between the audio (every icy-metaint bytes a length and so much text) taken out: we never
 * ask for them, and a few send them all the same */
static int on_data(void *arg, const void *d, size_t n)
{
    struct stream *s = arg; const uint8_t *p = d;
    if (!s->metaint) return audio(s, p, n);
    while (n) {
        if (s->meta) { size_t k = (size_t)s->meta < n ? (size_t)s->meta : n; s->meta -= (int)k; p += k; n -= k; if (!s->meta) s->until_meta = s->metaint; continue; }
        if (!s->until_meta) { s->meta = *p++ * 16; n--; if (!s->meta) s->until_meta = s->metaint; continue; }
        size_t k = (size_t)s->until_meta < n ? (size_t)s->until_meta : n;
        if (audio(s, p, k)) return 1;
        s->until_meta -= (int)k; p += k; n -= k;
    }
    return 0;
}

/* a playlist's first address into OUT (.m3u: a line that is none of its comments; .pls: "File1=..."); -1 none, -2 HLS */
static int list_first(const struct stream *s, char *out, size_t cap)
{
    const char *p = s->list.p, *end = p + s->list.n;
    if (!p) return -1;
    if (memmem(p, s->list.n, "#EXT-X-", 7)) return -2;
    while (p < end) {
        const char *e = memchr(p, '\n', (size_t)(end - p)); if (!e) e = end;
        const char *a = p, *z = e; p = e + 1;
        if (z - a > 3 && !memcmp(a, "\xef\xbb\xbf", 3)) a += 3;
        while (a < z && isspace((unsigned char)*a)) a++;
        while (z > a && isspace((unsigned char)z[-1])) z--;
        if (z - a > 4 && !strncasecmp(a, "File", 4) && memchr(a, '=', (size_t)(z - a))) a = (const char *)memchr(a, '=', (size_t)(z - a)) + 1;
        else if (a == z || *a == '#' || *a == '[' || (memchr(a, '=', (size_t)(z - a)) && !memmem(a, (size_t)(z - a), "://", 3))) continue;
        char ref[HTTP_URL_MAX];
        if (a == z || (size_t)(z - a) >= sizeof ref) continue;
        memcpy(ref, a, (size_t)(z - a)); ref[z - a] = 0;
        if (!http_join(s->from, ref, out, cap)) return 0;
    }
    return -1;
}

/* Connects until told to stop: 0 it dropped (try again), -1 it will never play (WHY) */
static int fetch_once(struct stream *s)
{
    char err[200] = "", *url = malloc(HTTP_URL_MAX); int rc = -1;
    if (!url) { snprintf(s->why, sizeof s->why, "out of memory"); return -1; }
    snprintf(url, HTTP_URL_MAX, "%s", s->url);
    for (int hop = 0; !s->stop; hop++) {
        s->from[0] = 0; s->status = 0; s->bad = 0; s->decided = K_UNKNOWN; s->nfirst = 0; s->list.n = 0;
        struct http r = { .url = url, .agent = AGENT, .redirects = 5, .verify = 1, .away = !test_directory(), .icy = 1, .connect_s = 6, .low_s = 15, .low_bytes = 1,
                          .stop = &s->stop, .head = on_head, .data = on_data, .field = on_field, .arg = s, .from = s->from, .from_cap = HTTP_URL_MAX };
        int h = http_run(&r, err, sizeof err);
        if (s->stop) break;
        if (h == HTTP_OK && s->status == 200 && !s->decided && s->nfirst && decide(s) && s->stop) break;       /* (a playlist shorter than what decide waits for) */
        if (s->status && s->status != 200) { snprintf(s->why, sizeof s->why, "it answers with HTTP %d", s->status); rc = s->status >= 500 || s->status == 429 ? 0 : -1; break; }
        if (s->bad) { snprintf(s->why, sizeof s->why, "it sends a kind of audio the Echo cannot play"); break; }
        if (s->decided != K_LIST) { snprintf(s->why, sizeof s->why, h == HTTP_FAILED ? "no connection (%.120s)" : "it ended", err); rc = 0; break; }
        int l = hop < 3 ? list_first(s, url, HTTP_URL_MAX) : -1;
        if (l) { snprintf(s->why, sizeof s->why, l == -2 ? "it sends a kind of stream the Echo cannot play (HLS)" : "its playlist names no station"); break; }
    }
    free(url);
    return rc;
}

/* Connections one after the other, further and further apart when they do not last.  One that never gave a sound is
 * tried twice only: the next station is the better answer then */
static void *fetcher(void *arg)
{
    struct stream *s = arg; const char *e = getenv("HASSMIC_RADIO_BACKOFF_MS"); int unit = e ? atoi(e) : 1000, fails = 0;
    static const int wait[] = { 1, 2, 4, 8, 16, 16, 16 };
    while (!s->stop) {
        long long from = now_ms(), had = s->got; int rc = fetch_once(s);
        if (s->stop) break;
        pthread_mutex_lock(&s->m);
        int sound = s->sound; if (s->got > had && now_ms() - from > 20LL * unit) fails = 0;
        if (rc || fails >= (sound ? (int)(sizeof wait / sizeof *wait) : 1)) { s->over = 1; pthread_cond_broadcast(&s->c); pthread_mutex_unlock(&s->m); break; }
        s->dropped = 1; pthread_cond_broadcast(&s->c);
        pthread_mutex_unlock(&s->m);
        LOGT(LOG_MUSIC, "radio: the station dropped, connecting again in %d s\n", wait[fails]);
        long long until = now_ms() + (long long)wait[fails++] * unit;
        while (!s->stop && now_ms() < until) usleep(unit < 1000 ? 5000 : 100000);
    }
    atomic_fetch_sub(&fetchers, 1);
    stream_free(s);
    return NULL;
}
static struct stream *stream_open(const char *url)
{
    struct stream *s; pthread_t t; pthread_attr_t a;
    for (int i = 0; i < 40 && atomic_load(&fetchers) > 3; i++) usleep(100000);          /* those that hang in a name's lookup */
    if (atomic_load(&fetchers) > 3 || !(s = calloc(1, sizeof *s))) return NULL;
    pthread_mutex_init(&s->m, NULL); cond_mono(&s->c); atomic_store(&s->refs, 2);
    snprintf(s->url, sizeof s->url, "%s", url);
    s->ring = malloc(RING);
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 * 1024);
    atomic_fetch_add(&fetchers, 1);
    if (!s->ring || pthread_create(&t, &a, fetcher, s)) { atomic_fetch_sub(&fetchers, 1); atomic_store(&s->refs, 1); stream_free(s); s = NULL; }
    pthread_attr_destroy(&a);
    return s;
}
static void stream_close(struct stream *s)
{
    pthread_mutex_lock(&s->m); s->stop = 1; pthread_cond_broadcast(&s->c); pthread_mutex_unlock(&s->m);
    stream_free(s);
}

/* ---------------------------------------------------------------- the player */

static int stale(unsigned gen) { pthread_mutex_lock(&R.lock); int s = !R.want || R.gen != gen; pthread_mutex_unlock(&R.lock); return s; }
static void state_set(unsigned gen, int state)
{
    pthread_mutex_lock(&R.lock);
    if (R.gen == gen && R.want && R.state != state) { R.state = state; pthread_cond_broadcast(&R.cond); }
    pthread_mutex_unlock(&R.lock);
}
/* under the assistant (duck.c), and under a ringing timer, which is no run of the assistant's */
static float duck_to(void)
{
    static long long at; static int ringing;
    if (now_ms() - at > 250 && !pthread_mutex_trylock(&core_lock)) { char s[8]; ringing = core_timers_ringing(s, sizeof s) > 0; pthread_mutex_unlock(&core_lock); at = now_ms(); }
    return ringing || duck_active() ? settings_duck_gain() : 1;
}

struct player { uint8_t in[16384]; size_t n; mp3dec_t mp3; struct aac_stream *aac; int16_t pcm[8192], st[8192]; float g; unsigned rate; int open; };

static void out_close(struct player *p) { if (p->open) radio_close(); p->open = 0; }
static int out(struct player *p, unsigned frames, unsigned ch, unsigned rate, unsigned gen)       /* nonzero: no output */
{
    if (p->open && p->rate != rate) out_close(p);
    if (!p->open) { if (radio_open(rate, 2)) return -1; p->open = 1; p->rate = rate; p->g = duck_to(); }
    int16_t *o = p->pcm;
    if (ch != 2) { for (unsigned i = 0; i < frames; i++) p->st[2 * i] = p->st[2 * i + 1] = p->pcm[i * ch]; o = p->st; }
    music_duck(o, frames, rate, &p->g, duck_to());
    while (radio_queued_us() > 120000 && !stale(gen)) usleep(5000);         /* a little ahead only: a pause and the duck are heard at once */
    if (stale(gen)) return 0;
    musiclight_feed(o, frames, 2, rate, radio_queued_us());
    return radio_write(o, frames * 4) < 0 ? -1 : 0;
}
/* one frame of what is in p->in: how many bytes of it are done with (0: more is needed), *FRAMES of sound */
static size_t decode(struct player *p, int kind, unsigned *frames, unsigned *ch, unsigned *rate)
{
    *frames = 0;
    if (kind == K_MP3) {
        mp3dec_frame_info_t i; int s = mp3dec_decode_frame(&p->mp3, p->in, (int)p->n, p->pcm, &i);
        if (s > 0) { *frames = (unsigned)s; *ch = (unsigned)i.channels; *rate = (unsigned)i.hz; }
        return (size_t)i.frame_bytes;
    }
    size_t at = 0, l = 0;
    while (at + 9 < p->n && !(l = adts_len(p->in + at))) at++;
    if (!l) return at;
    if (at + l > p->n) return at;
    if (at + l + 1 < p->n && (p->in[at + l] != 0xff || (p->in[at + l + 1] & 0xf6) != 0xf0)) return at + 1;      /* (a sync in the middle of data) */
    *frames = aac_stream_frame(p->aac, p->in + at, l, p->pcm, sizeof p->st / sizeof *p->st / 2, ch, rate);      /* (out() makes two channels of one) */
    return at + l;
}

static void began(unsigned gen);
/* One station until it ends or something else is wanted: 1 it played, 0 it never did.  Why it ended into WHY */
static int play(struct player *p, const char *url, unsigned gen, char *why, size_t cap)
{
    struct stream *s = stream_open(url); int played = 0, filling = 1, kind = 0; long long first = 0, dry = 0; size_t silent = 0;
    if (!s) { snprintf(why, cap, "too many connections still end; try again in a minute"); return 0; }
    p->n = 0; p->aac = NULL;
    while (!stale(gen)) {
        size_t want = sizeof p->in - p->n, got = 0; int over, dropped;
        pthread_mutex_lock(&s->m);
        if (!s->over && (filling || !s->n)) wait_ms(&s->c, &s->m, 100);
        if (!kind && s->kind) { kind = s->kind; mp3dec_init(&p->mp3); if (kind == K_AAC && !(p->aac = aac_stream_open())) { snprintf(s->why, sizeof s->why, "it sends AAC, which this Echo cannot play"); pthread_mutex_unlock(&s->m); break; } }
        over = s->over; dropped = s->dropped;
        if (s->n && !first) first = now_ms();
        /* a second and a half of it before the first sound, and again after it ran dry: the network's hiccups */
        if (filling && s->n && (s->n > 48 * 1024 || now_ms() - first > 1500 || over)) filling = 0;
        if (!filling)
            while (want && s->n) { size_t k = s->n < want ? s->n : want; if (k > RING - s->head) k = RING - s->head; memcpy(p->in + p->n, s->ring + s->head, k); p->n += k; want -= k; got += k; s->head = (s->head + k) % RING; s->n -= k; }
        if (got) pthread_cond_broadcast(&s->c);
        size_t left = s->n;
        pthread_mutex_unlock(&s->m);
        if (!filling && !left && !got) {                /* ran dry */
            if (!dry) dry = now_ms();
            if (over) break;
            if (now_ms() - dry > 400) { filling = 1; first = 0; }
        }
        if (filling || !got) {
            if (over && filling && !left) break;
            if (played && dry && now_ms() - dry > 1500) { state_set(gen, AGAIN); out_close(p); }
            else if (played && dropped && !left) state_set(gen, AGAIN);
            continue;
        }
        dry = 0;
        /* whole frames as long as there is enough behind them for the decoder to be sure of the next */
        for (int more = 1; more && !stale(gen); ) {
            unsigned frames, ch = 0, rate = 0; size_t need = kind == K_MP3 && !over ? 4096 : 0;
            if (p->n <= need) break;
            size_t used = decode(p, kind, &frames, &ch, &rate);
            if (!used) { if (p->n < sizeof p->in) break; used = p->n / 2; }
            if (used > p->n) used = p->n;
            memmove(p->in, p->in + used, p->n - used); p->n -= used;
            if (!frames) { silent += used; more = silent < NOTHING_AFTER; continue; }
            silent = 0;
            if (rate < 8000 || rate > 48000) { more = 0; silent = NOTHING_AFTER; continue; }
            if (!played) {
                played = 1;
                pthread_mutex_lock(&s->m); s->sound = 1; pthread_mutex_unlock(&s->m);
                core_music(R.src, 1);                   /* the other music pauses */
                began(gen);
            }
            state_set(gen, PLAYING);
            if (out(p, frames, ch, rate, gen)) { snprintf(why, cap, "the speaker is not free"); goto end; }
        }
        if (silent >= NOTHING_AFTER) { snprintf(why, cap, "there is no sound the Echo can play in it"); goto end; }
    }
    pthread_mutex_lock(&s->m); snprintf(why, cap, "%s", s->why); pthread_mutex_unlock(&s->m);
end:
    stream_close(s); aac_stream_close(p->aac); p->aac = NULL;
    return played;
}

static int same_name(const char *a, const char *b) { while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++; return !*a && !*b; }
static int step(int dir)                    /* R.lock held: the next station of another name in the list, 0 there is none */
{
    for (int k = 1; k < R.n; k++) {
        int i = ((R.at + dir * k) % R.n + R.n) % R.n;
        if (!same_name(R.list[i].name, R.list[R.at].name)) { R.at = i; return 1; }
    }
    return 0;
}
/* why it failed, for the log: the station's address is in some errors, and what somebody listens to is theirs */
static void log_why(const char *what, const char *why, const char *url)
{
    char host[100], t[200]; const char *h = strstr(url, "://"); h = h ? h + 3 : url;
    snprintf(host, sizeof host, "%.*s", (int)strcspn(h, ":/?"), h);
    log_private("radio: %-s: %-s", what, log_unnamed(t, sizeof t, why, host));
}
static void go_locked(void) { R.want = 1; R.gen++; R.tries = TRY_MAX; R.paused_at = 0; R.after_call = 0; R.state = TUNING; pthread_cond_broadcast(&R.cond); }     /* R.lock held: the station it was */
static void *player(void *arg)
{
    struct player *p = NULL; int on = 0; (void)arg;
    for (;;) {
        struct station st; unsigned gen; char why[160] = "";
        pthread_mutex_lock(&R.lock);
        if (!R.want) {
            pthread_mutex_unlock(&R.lock);
            if (p) { out_close(p); free(p); p = NULL; }         /* asleep it holds nothing */
            if (on) { on = 0; core_music(R.src, 0); }
            pthread_mutex_lock(&R.lock);
            while (!R.want && !R.ask_call) pthread_cond_wait(&R.cond, &R.lock);
            if (!R.want) {              /* is the call over, or did another source end during it?  (core_lock: not where unyield comes from) */
                R.ask_call = 0; pthread_mutex_unlock(&R.lock);
                int over = core_call_status(NULL, 0) == CALL_IDLE;
                pthread_mutex_lock(&R.lock); if (over && R.after_call && !R.want && R.n) go_locked(); pthread_mutex_unlock(&R.lock);
                continue;
            }
        }
        gen = R.gen; st = R.list[R.at]; R.state = TUNING; pthread_cond_broadcast(&R.cond);
        pthread_mutex_unlock(&R.lock);
        if (!p && !(p = calloc(1, sizeof *p))) snprintf(why, sizeof why, "out of memory");
        log_private("radio: %s", st.name);
        int played = p ? play(p, st.url, gen, why, sizeof why) : 0;
        if (played) on = 1;
        pthread_mutex_lock(&R.lock);
        if (R.gen != gen || !R.want) { pthread_mutex_unlock(&R.lock); if (p) out_close(p); continue; }
        /* one that never played: the next that was found, unless it was asked for by itself */
        if (!played && ++R.tries < TRY_MAX && R.tries < R.n) { R.at = (R.at + R.dir + R.n) % R.n; pthread_mutex_unlock(&R.lock); log_why("it does not play, the next one", why, st.url); continue; }
        R.want = 0; R.state = FAILED; snprintf(R.why, sizeof R.why, "%s", why); R.paused_at = played ? now_ms() : 0;        /* (the button tries again) */
        pthread_cond_broadcast(&R.cond);
        pthread_mutex_unlock(&R.lock);
        log_why("given up", why, st.url);
    }
    return NULL;
}

/* ---------------------------------------------------------------- what the rest of the Echo asks of it (core.h struct music_source) */

static int halt(int state, long long paused_at)     /* 1: it was on */
{
    pthread_mutex_lock(&R.lock);
    int was = R.want;
    if (was) { R.want = 0; R.gen++; R.state = state; R.paused_at = paused_at; pthread_cond_broadcast(&R.cond); }
    pthread_mutex_unlock(&R.lock);
    return was;
}
static int go_on(void)                              /* it was paused not long ago */
{
    pthread_mutex_lock(&R.lock);
    int ok = !R.want && R.n && R.paused_at && now_ms() - R.paused_at < RESUME_MS;
    if (ok) go_locked();
    pthread_mutex_unlock(&R.lock);
    return ok;
}
/* another source took over, or a call began: after the call it is heard again, as a phone's music is */
static void src_pause(void)
{
    int call = call_claimed() != CALL_NOBODY;
    if (halt(call ? PAUSED : OFF, call ? now_ms() : 0)) { pthread_mutex_lock(&R.lock); R.after_call = call; pthread_mutex_unlock(&R.lock); }
    else if (!call) { pthread_mutex_lock(&R.lock); R.paused_at = 0; if (R.state == PAUSED) R.state = OFF; pthread_mutex_unlock(&R.lock); }        /* the button is the other's now */
}
static int src_stop(void)
{
    pthread_mutex_lock(&R.lock); R.after_call = 0; pthread_mutex_unlock(&R.lock);
    return halt(PAUSED, now_ms());
}
static int src_button(int resume) { return resume ? go_on() : src_stop(); }
static int src_skip(int dir)
{
    pthread_mutex_lock(&R.lock);
    int ok = R.want && step(dir);
    if (ok) { R.gen++; R.dir = dir; R.tries = 0; R.state = TUNING; pthread_cond_broadcast(&R.cond); }
    pthread_mutex_unlock(&R.lock);
    return ok;
}
static void src_unyield(void)
{
    pthread_mutex_lock(&R.lock); if (R.after_call) { R.ask_call = 1; pthread_cond_broadcast(&R.cond); } pthread_mutex_unlock(&R.lock);
}
static void src_volume(int percent) { (void)percent; }

static void start(const struct station *s, int n, int at)
{
    pthread_mutex_lock(&R.lock);
    memcpy(R.list, s, sizeof *s * (size_t)n); R.n = n; R.at = at; R.dir = 1; R.tries = 0; R.after_call = 0; R.paused_at = 0;
    R.want = 1; R.gen++; R.state = TUNING; R.why[0] = 0; pthread_cond_broadcast(&R.cond);
    pthread_mutex_unlock(&R.lock);
}
/* Waits up to MS until it is known whether it plays: 1 it does, 0 not known yet, -1 not (WHY).  S: which it is now */
static int settled(int ms, const struct limit *l, struct station *s, char *why, size_t cap)
{
    long long until = limit_end(l, ms); int r = 0;
    pthread_mutex_lock(&R.lock);
    while (R.want && R.state == TUNING && now_ms() < until && !limit_stopped(l)) wait_ms(&R.cond, &R.lock, 100);
    if (R.state == PLAYING) r = 1; else if (R.state == FAILED) { r = -1; snprintf(why, cap, "%s", R.why); }
    if (R.n) *s = R.list[R.at];
    pthread_mutex_unlock(&R.lock);
    return r;
}

/* ---------------------------------------------------------------- the favourites and the last station, kept */

static void state_path(char *out, size_t cap, const char *name) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", name); }
static char *read_file(const char *name, size_t max, size_t *n)
{
    char p[300], *t = malloc(max + 1); FILE *f;
    state_path(p, sizeof p, name); *n = 0;
    if (!t || !(f = fopen(p, "r"))) { free(t); return NULL; }
    *n = fread(t, 1, max, f); t[*n] = 0; fclose(f);
    return t;
}
static void put_station(struct buf *b, const struct station *s, int all)
{
    puts_(b, "{\"id\":"); put_json(b, s->id); puts_(b, ",\"name\":"); put_json(b, s->name);
    if (s->own[0]) { puts_(b, ",\"own\":"); put_json(b, s->own); }
    if (all) { puts_(b, ",\"url\":"); put_json(b, s->url); }
    putf(b, ",\"country\":\"%s\",\"codec\":\"%s\",\"kbps\":%d}", s->cc, s->codec, s->kbps);
}
static int uuid(const char *s) { return strlen(s) == 36 && strspn(s, "0123456789abcdefABCDEF-") == 36; }
static void one_line(char *s) { for (char *c = s; *c; c++) if ((unsigned char)*c < 0x20 || *c == 0x7f) *c = ' '; size_t n = strlen(s), i = strspn(s, " "); memmove(s, s + i, n - i + 1); for (n = strlen(s); n && s[n - 1] == ' '; ) s[--n] = 0; }
static int get_station(const struct json *j, int t, struct station *s)
{
    memset(s, 0, sizeof *s);
    json_str(j, json_get(j, t, "id"), s->id, sizeof s->id); json_str(j, json_get(j, t, "name"), s->name, sizeof s->name); json_str(j, json_get(j, t, "own"), s->own, sizeof s->own);
    json_str(j, json_get(j, t, "url"), s->url, sizeof s->url); json_str(j, json_get(j, t, "country"), s->cc, sizeof s->cc); json_str(j, json_get(j, t, "codec"), s->codec, sizeof s->codec);
    s->kbps = (int)json_int(j, json_get(j, t, "kbps"), 0);
    return uuid(s->id) && s->name[0] && s->url[0];
}
static void save(void)
{
    struct buf b = { 0 }; char p[300]; static char *was; static size_t nwas;     /* save_lock; flash: only when it changed */
    pthread_mutex_lock(&save_lock);
    pthread_mutex_lock(&R.lock);
    puts_(&b, "{\"favourites\":[");
    for (int i = 0; i < R.nfav; i++) { puts_(&b, i ? ",\n" : "\n"); put_station(&b, &R.fav[i], 1); }
    puts_(&b, "],\n\"last\":"); if (R.last.id[0]) put_station(&b, &R.last, 1); else puts_(&b, "null");
    puts_(&b, "}\n");
    pthread_mutex_unlock(&R.lock);
    state_path(p, sizeof p, "direct-radio.json");
    if (b.bad || (was && nwas == b.n && !memcmp(was, b.p, b.n))) buf_free(&b);
    else if (statefile_write(p, 0600, b.p, b.n)) { fprintf(stderr, "radio: favourites not saved: %s\n", strerror(errno)); buf_free(&b); }
    else { free(was); was = b.p; nwas = b.n; }
    pthread_mutex_unlock(&save_lock);
}
static void load(void)
{
    size_t n; char *t = read_file("direct-radio.json", 65536, &n); struct json j = { 0 };
    if (t && !json_parse(&j, t, n)) {
        JSON_EACH(&j, json_get(&j, 0, "favourites"), k) if (R.nfav < FAVS_MAX && get_station(&j, k, &R.fav[R.nfav])) R.nfav++;
        if (!get_station(&j, json_get(&j, 0, "last"), &R.last)) memset(&R.last, 0, sizeof R.last);
    }
    json_free(&j); free(t);
}

/* where the Echo is, for stations near by: the town and the country of the time zone, both from the AI page (direct.json) */
static void home(char cc[3], char *town, size_t cap)
{
    size_t n; char *t = read_file("direct.json", 1 << 18, &n), zone[80] = ""; struct json j = { 0 };
    cc[0] = town[0] = 0;
    if (t && !json_parse(&j, t, n)) { json_str(&j, json_get(&j, 0, "zone"), zone, sizeof zone); json_str(&j, json_get(&j, 0, "place"), town, cap); }
    json_free(&j);
    if (t) { memset(t, 0, n); __asm__ volatile("" : : "r"(t) : "memory"); }         /* (the AIs' keys are in it) */
    free(t);
    town[strcspn(town, ",")] = 0;
    if (zone[0]) clock_zone_country(zone, cc);
}

/* ---------------------------------------------------------------- the directory */

#define SUFFIX ".api.radio-browser.info"
/* Its servers, as it asks to find them: the addresses behind all.api..., each one's name looked up again.  A name only
 * counts inside that domain, and its certificate is checked against it.  In no fixed order: the load is spread */
static int servers(char out[][80], int max)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static char known[3][80]; static int n; static time_t at;
    const char *e = test_directory(); int k = 0; struct timespec now;
    if (e) {
        for (; *e && k < max; k++) { size_t l = strcspn(e, ","); snprintf(out[k], 80, "%.*s", (int)l, e); e += l; e += *e == ','; }
        return k;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    pthread_mutex_lock(&m);
    if (!n || now.tv_sec - at > 86400) {
        struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *ai = NULL; n = 0;
        if (!getaddrinfo("all" SUFFIX, "443", &hints, &ai)) {
            int skip = (int)(now.tv_nsec / 1000 % 3), looked = 0;
            for (struct addrinfo *a = ai; a && n < 3 && looked < 5; a = a->ai_next) {
                char h[80]; size_t l;
                if (skip-- > 0 && a->ai_next) continue;
                looked++;
                if (getnameinfo(a->ai_addr, a->ai_addrlen, h, sizeof h, NULL, 0, NI_NAMEREQD) || (l = strlen(h)) <= sizeof SUFFIX - 1 || strcasecmp(h + l - (sizeof SUFFIX - 1), SUFFIX)) continue;
                if (strspn(h, "abcdefghijklmnopqrstuvwxyz0123456789.-") != l) continue;
                int dup = 0; for (int i = 0; i < n; i++) dup |= !strcmp(known[i] + 8, h);
                if (!dup && l < 60) snprintf(known[n++], 80, "https://%.60s", h);
            }
            freeaddrinfo(ai);
        }
        at = now.tv_sec;
    }
    for (int i = 0; i < n && k < max; i++) snprintf(out[k++], 80, "%s", known[(i + now.tv_nsec / 1000 % n) % n]);
    pthread_mutex_unlock(&m);
    if (k < max) snprintf(out[k++], 80, "https://all" SUFFIX);       /* (its certificate names that too) */
    return k;
}

static int collect(void *arg, const void *d, size_t n) { struct buf *b = arg; if (b->n + n > 1 << 20) return 1; put(b, d, n); return b->bad; }
/* GET PATH from one of the servers, the next one when one does not answer: 0 and the answer in O and J */
static int ask(const char *path, const struct limit *l, struct buf *o, struct json *j)
{
    char base[4][80], url[1200], err[200] = "no server"; int n = servers(base, 4);
    for (int i = 0; i < n && !limit_stopped(l); i++) {
        if (l->end - now_ms() < 500) break;
        snprintf(url, sizeof url, "%s%s", base[i], path); o->n = 0;
        struct http r = { .url = url, .agent = AGENT, .redirects = 2, .redirect_https = !test_directory(), .verify = 1, .connect_s = 4, .total_s = limit_s(limit_end(l, 7000)), .stop = l->stop, .data = collect, .arg = o };
        int rc = http_run(&r, err, sizeof err);
        if (!rc && r.status == 200 && o->n && !o->bad && !json_parse(j, o->p, o->n)) return 0;
        if (!rc) snprintf(err, sizeof err, "HTTP %d", r.status);
        json_free(j); memset(j, 0, sizeof *j);
    }
    fprintf(stderr, "radio: the directory cannot be reached: %s\n", err);
    return -1;
}
/* A station gave its first sound: it is the last one played, and the directory, which counts how often each is started
 * (once a day and listener), hears of it once a day.  A thread of its own: the flash and the network take their time */
static void *began_thread(void *arg)
{
    static struct { char id[40]; long long at; } told[8]; static int next;
    char id[40], base[4][80], url[200], err[100]; struct buf o = { 0 }; int known = 0;
    snprintf(id, sizeof id, "%s", (char *)arg); free(arg);
    save();
    pthread_mutex_lock(&R.lock);
    for (int i = 0; i < 8; i++) known |= !strcmp(told[i].id, id) && now_ms() - told[i].at < 86400000LL;
    if (!known) { memcpy(told[next].id, id, sizeof id); told[next].at = now_ms(); next = (next + 1) % 8; }
    pthread_mutex_unlock(&R.lock);
    int n = known ? 0 : servers(base, 4);
    for (int i = 0; i < n && i < 2; i++) {
        snprintf(url, sizeof url, "%.79s/json/url/%s", base[i], id); o.n = 0;
        struct http r = { .url = url, .agent = AGENT, .verify = 1, .connect_s = 5, .total_s = 10, .data = collect, .arg = &o };
        if (!http_run(&r, err, sizeof err) && r.status == 200) break;
    }
    buf_free(&o);
    return NULL;
}
static void began(unsigned gen)
{
    pthread_t t; char *id = NULL;
    pthread_mutex_lock(&R.lock);
    if (R.gen == gen && R.n) { R.last = R.list[R.at]; id = strdup(R.last.id); }
    pthread_mutex_unlock(&R.lock);
    if (!id) return;
    if (pthread_create(&t, NULL, began_thread, id)) free(id); else pthread_detach(t);
}

/* ---------------------------------------------------------------- finding a station */

/* Words as they are compared: small letters, accents off, one space between them, numbers as digits ("Radio One" is
 * "Radio 1" too) */
static void fold(const char *in, char *out, size_t cap)
{
    static const char plain[] = "aaaaaaaceeeeiiiidnooooo ouuuuypsaaaaaaaceeeeiiiidnooooo ouuuuypy";      /* U+00C0..U+00FF */
    static const char *const num[] = { "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten" };
    char t[200]; size_t n = 0, o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && n + 2 < sizeof t; p++) {
        if (isalnum(*p)) t[n++] = (char)tolower(*p);
        else if (*p == 0xc3 && p[1] >= 0x80 && p[1] <= 0xbf) t[n++] = plain[*++p - 0x80];
        else if (*p >= 0x80) t[n++] = (char)*p;                             /* (other scripts: compared as they are) */
        else if (*p == '\'') continue;
        else if (n && t[n - 1] != ' ') t[n++] = ' ';
    }
    while (n && t[n - 1] == ' ') n--;
    t[n] = 0; out[0] = 0;
    char *save_, *w = strtok_r(t, " ", &save_);
    for (; w; w = strtok_r(NULL, " ", &save_)) {
        char d[12]; for (int i = 0; i < 11; i++) if (!strcmp(w, num[i])) { snprintf(d, sizeof d, "%d", i); w = d; break; }
        int k = snprintf(out + o, cap - o, "%s%s", o ? " " : "", w);
        if (k < 0 || (size_t)k >= cap - o) { out[o] = 0; break; }
        o += (size_t)k;
    }
}
static int filler(const char *w)            /* words that say "a station" and not which */
{
    static const char *const f[] = { "radio", "station", "stations", "music", "some", "the", "a", "an", "any", "live", "online", "internet", "channel", "fm", "am", "play", "of", "from", "in", "my", "favourite", "favourites", "favorite", "favorites" };
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) if (!strcmp(w, f[i])) return 1;
    return 0;
}
static void squeeze(char *s) { char *o = s; for (; *s; s++) if (*s != ' ') *o++ = *s; *o = 0; }

struct want { char q[100], tight[100], word[8][32]; int n, genre, place; char cc[3], town[60]; };
static void want_of(struct want *w, const char *words, const char *kind)
{
    char t[100], *s_, *p;
    memset(w, 0, sizeof *w); fold(words, w->q, sizeof w->q); snprintf(w->tight, sizeof w->tight, "%s", w->q); squeeze(w->tight);
    w->genre = !strcmp(kind, "genre"); w->place = !strcmp(kind, "place");
    for (int all = 0; all < 2 && !w->n; all++) {        /* (only fillers: "The Station" is a name as well) */
        snprintf(t, sizeof t, "%s", w->q);
        for (p = strtok_r(t, " ", &s_); p && w->n < 8; p = strtok_r(NULL, " ", &s_)) if (all || !filler(p)) snprintf(w->word[w->n++], sizeof *w->word, "%s", p);
    }
}
static int has_word(const char *spaced, const char *tight, const char *w)   /* a short word whole, a longer one also inside ("jazzfm91") */
{
    char a[260], b[40]; if (strlen(w) > 2 && strstr(tight, w)) return 1;
    snprintf(a, sizeof a, " %s ", spaced); snprintf(b, sizeof b, " %s ", w);
    return strstr(a, b) != NULL;
}

struct hit { struct station s; int score, words; };
#define HITS_MAX 100
struct found { struct hit h[HITS_MAX]; int n, whole; };      /* whole: one has every word asked for */

static int playable(const char *codec) { return !strcasecmp(codec, "MP3") || ((!strcasecmp(codec, "AAC") || !strcasecmp(codec, "AAC+")) && aac_stream_usable()); }
static void take(struct found *f, const struct want *w, const struct json *j)
{
    JSON_EACH(j, 0, k) {
        struct hit h; char name[160], tight[160], other[240], tags[200], state[60], ot[240]; int in_name = 0;
        if (f->n == HITS_MAX) return;
        memset(&h, 0, sizeof h);
        struct station *s = &h.s;
        json_str(j, json_get(j, k, "stationuuid"), s->id, sizeof s->id); json_str(j, json_get(j, k, "name"), s->name, sizeof s->name); one_line(s->name);
        json_str(j, json_get(j, k, "codec"), s->codec, sizeof s->codec); json_str(j, json_get(j, k, "countrycode"), s->cc, sizeof s->cc);
        int u = json_get(j, k, "url_resolved"); struct jtok *t = u >= 0 ? &j->t[u] : NULL;
        if (!t || t->end - t->start < 8) u = json_get(j, k, "url"), t = u >= 0 ? &j->t[u] : NULL;
        if (!t || t->end - t->start >= (int)sizeof s->url || !json_str(j, u, s->url, sizeof s->url)) continue;
        if (!uuid(s->id) || !s->name[0] || !playable(s->codec) || json_int(j, json_get(j, k, "hls"), 0) || !json_bool(j, json_get(j, k, "lastcheckok"), 1)) continue;
        if (strncmp(s->url, "http://", 7) && strncmp(s->url, "https://", 8)) continue;
        if (strspn(s->cc, "ABCDEFGHIJKLMNOPQRSTUVWXYZ") != 2) s->cc[0] = 0;
        for (char *c = s->codec; *c; c++) if (!isalnum((unsigned char)*c) && *c != '+') *c = 0;
        long long clicks = json_int(j, json_get(j, k, "clickcount"), 0); s->kbps = (int)json_int(j, json_get(j, k, "bitrate"), 0);
        int dup = 0; for (int i = 0; i < f->n && !dup; i++) dup = !strcmp(f->h[i].s.url, s->url) || !strcmp(f->h[i].s.id, s->id);
        if (dup) continue;
        json_str(j, json_get(j, k, "tags"), tags, sizeof tags); json_str(j, json_get(j, k, "state"), state, sizeof state);
        fold(s->name, name, sizeof name); snprintf(tight, sizeof tight, "%s", name); squeeze(tight);
        snprintf(ot, sizeof ot, "%.60s %.170s", state, tags); fold(ot, other, sizeof other); snprintf(ot, sizeof ot, "%s", other); squeeze(ot);
        for (int i = 0; i < w->n; i++) { int a = has_word(name, tight, w->word[i]); in_name += a; h.words += a || has_word(other, ot, w->word[i]); }
        /* the words first, then where it is, then how many listen to it */
        h.score = 60 * h.words / w->n;
        if (!w->genre) h.score += 30 * in_name / w->n + (!strcmp(tight, w->tight) ? 40 : !strncmp(tight, w->tight, strlen(w->tight)) ? 15 : 0);
        if (w->cc[0] && !strcmp(w->cc, s->cc)) h.score += 14;
        if (w->town[0] && (strstr(name, w->town) || strstr(other, w->town))) h.score += 12;
        for (; clicks > 0 && h.score < 1000; clicks /= 2) h.score += 3;
        if (s->kbps > 256) h.score -= 8;                    /* a lot of Wi-Fi for what the Echo's speaker gives */
        if (s->kbps && s->kbps < 48) h.score -= 6;
        f->h[f->n++] = h;
        if (h.words == w->n) f->whole = 1;
    }
}
static void url_word(struct buf *b, const char *s) { for (; *s; s++) if (isalnum((unsigned char)*s)) put(b, s, 1); else putf(b, "%%%02X", (unsigned char)*s); }
static int query(struct found *f, const struct want *w, const char *by, const char *words, const char *cc, const struct limit *l)
{
    struct buf p = { 0 }, o = { 0 }; struct json j = { 0 };
    putf(&p, "/json/stations/search?limit=60&hidebroken=true&order=clickcount&reverse=true&%s=", by); url_word(&p, words);
    if (cc && cc[0]) putf(&p, "&countrycode=%s", cc);
    int rc = p.bad || !p.p ? -1 : ask(p.p, l, &o, &j);
    if (!rc) take(f, w, &j);
    json_free(&j); buf_free(&o); buf_free(&p);
    return rc;
}
static int better(const void *a, const void *b) { const struct hit *x = a, *y = b; return y->score != x->score ? y->score - x->score : strcmp(x->s.id, y->s.id); }

/* The stations WORDS mean, the best first, into OUT: how many; -1 the directory could not be asked.  KIND: "name",
 * "genre", "place" or "" not known.  CC: the country that was named, "" none: then the Echo's own counts more */
static int find(const char *words, const char *kind, const char *cc, struct station *out, int max, const struct limit *question)
{
    struct want *w = malloc(sizeof *w); struct found *f = calloc(1, sizeof *f); char t[100], town[60], sig[100] = ""; int bad = 0, asked = 0, n = -1;
    struct limit l = { question ? question->stop : NULL, limit_end(question, 12000) };
    if (!w || !f) goto out;
    want_of(w, words, kind); home(w->cc, town, sizeof town); fold(town, w->town, sizeof w->town);
    if (cc[0]) snprintf(w->cc, sizeof w->cc, "%s", cc);
    if (!w->n) { n = 0; goto out; }
    snprintf(t, sizeof t, "%.99s", words); one_line(t); for (char *c = t; *c; c++) *c = (char)tolower((unsigned char)*c);
    for (int i = 0; i < w->n; i++) { size_t l = strlen(sig); snprintf(sig + l, sizeof sig - l, "%s%s", l ? " " : "", w->word[i]); }     /* without the fillers */
#define ASK(by, what, where) (asked++, bad += query(f, w, by, what, where, &l) != 0)
    if (w->genre) {                                     /* near by first, then everywhere */
        if (w->cc[0]) ASK("tag", sig, w->cc);
        if (!cc[0] && f->n < 5) ASK("tag", sig, "");
        if (!f->whole) ASK("name", sig, cc);
    } else if (w->place) {
        ASK("state", sig, cc);
        ASK("name", sig, cc);
    } else {
        ASK("name", t, cc);
        if (f->n > 30 && !cc[0] && w->cc[0]) ASK("name", t, w->cc);       /* a common word: the popular ones elsewhere filled the list */
        /* "CBC Radio One" is listed as "CBC Radio 1" as well; the name has fewer words than were said ("... Toronto") */
        if (!f->whole && strcmp(t, w->q)) ASK("name", w->q, cc);
        if (!f->whole && strcmp(sig, w->q)) ASK("name", sig, cc);
        for (char *sp; !f->whole && asked < 6 && (sp = strrchr(t, ' ')); ) {
            char left[100]; struct want v; *sp = 0; fold(t, left, sizeof left); want_of(&v, left, "");
            if (!v.n || filler(v.word[0]) || strlen(v.word[0]) < 2) break;
            ASK("name", t, cc);
        }
        if (!kind[0] && (!f->whole || f->n < 5)) { if (w->cc[0]) ASK("tag", sig, w->cc); if (!cc[0]) ASK("tag", sig, ""); }
        if (!f->n) ASK("state", sig, cc);
    }
#undef ASK
    if (bad && !f->n) goto out;
    qsort(f->h, (size_t)f->n, sizeof *f->h, better);
    n = 0;
    for (int i = 0; i < f->n && n < max; i++) if (f->h[i].words * 2 >= w->n) out[n++] = f->h[i].s;      /* (half of the words at least) */
out:
    free(w); free(f);
    return n;
}

/* a favourite that W names: by its owner's name for it or the station's.  R.lock held; -1 none */
static int fav_named(const char *words)
{
    struct want w; int best = -1, most = 0; want_of(&w, words, "");
    for (int i = 0; i < R.nfav; i++) for (int own = 0; own < 2; own++) {
        char n[160], t[160]; int k = 0; fold(own ? R.fav[i].own : R.fav[i].name, n, sizeof n); snprintf(t, sizeof t, "%s", n); squeeze(t);
        if (!t[0]) continue;
        for (int x = 0; x < w.n; x++) k += has_word(n, t, w.word[x]);
        if (k == w.n && k) k = !strcmp(t, w.tight) ? 100 : own ? 50 : 10;       /* every word of it */
        else k = 0;
        if (k > most) { most = k; best = i; }
    }
    return best;
}
/* a favourite whose address moved: asked for by its id.  1: it has another now */
static int refreshed(struct station *s, const struct limit *l)
{
    char p[120]; struct buf o = { 0 }; struct json j = { 0 }; struct want w; struct found *f = calloc(1, sizeof *f); int moved = 0;
    snprintf(p, sizeof p, "/json/stations/byuuid?uuids=%s", s->id); want_of(&w, s->name, "");
    if (f && w.n && !ask(p, &(struct limit){ l ? l->stop : NULL, limit_end(l, 6000) }, &o, &j)) take(f, &w, &j);
    if (f && f->n && strcmp(f->h[0].s.url, s->url)) {
        moved = 1; memcpy(s->url, f->h[0].s.url, sizeof s->url);
        pthread_mutex_lock(&R.lock); for (int i = 0; i < R.nfav; i++) if (!strcmp(R.fav[i].id, s->id)) memcpy(R.fav[i].url, s->url, sizeof s->url); pthread_mutex_unlock(&R.lock);
    }
    json_free(&j); buf_free(&o); free(f);
    return moved;
}
/* a station by itself that start() began: 1 it plays, 0 not known yet, -1 not (WHY) */
static int settled_one(struct station *s, const struct limit *l, char *why, size_t cap)
{
    int r = settled(9000, l, s, why, cap);
    if (r < 0 && refreshed(s, l)) { start(s, 1, 0); r = settled(9000, l, s, why, cap); }
    return r;
}

/* ---------------------------------------------------------------- the AIs' tool */

static void no(struct buf *b, const char *why) { puts_(b, "{\"error\":"); put_json(b, why); puts_(b, "}"); }
static void told(struct buf *b, int r, const struct station *s, const char *why)
{
    char t[260];
    if (r < 0) { snprintf(t, sizeof t, "%s does not play: %s", s->name, why); no(b, t); return; }
    puts_(b, "{\"station\":"); put_json(b, s->name);
    if (s->cc[0]) putf(b, ",\"country\":\"%s\"", s->cc);
    puts_(b, r ? ",\"playing\":true}" : ",\"playing\":\"it still connects\"}");
}
static int star(const struct station *s, char *err, size_t cap)
{
    pthread_mutex_lock(&R.lock);
    int i = 0; while (i < R.nfav && strcmp(R.fav[i].id, s->id)) i++;
    int full = i == FAVS_MAX;
    if (i == R.nfav && !full) { R.fav[R.nfav++] = *s; R.fav[i].own[0] = 0; }
    pthread_mutex_unlock(&R.lock);
    if (full) snprintf(err, cap, "there are %d favourites already: remove one first", FAVS_MAX); else save();
    return full ? -1 : 0;
}
static int unstar(const char *id)
{
    int gone = 0;
    pthread_mutex_lock(&R.lock);
    for (int i = 0; i < R.nfav; i++) if (!strcmp(R.fav[i].id, id)) { memmove(R.fav + i, R.fav + i + 1, sizeof *R.fav * (size_t)(--R.nfav - i)); gone = 1; }
    pthread_mutex_unlock(&R.lock);
    if (gone) save();
    return gone ? 0 : -1;
}

void radio_tool(const struct json *j, int a, const struct limit *l, struct buf *b)
{
    char act[16], words[100], kind[12], cc[4], why[160] = ""; struct station s, *all; int n;
    memset(&s, 0, sizeof s);
    json_str(j, json_get(j, a, "action"), act, sizeof act); json_str(j, json_get(j, a, "search"), words, sizeof words); one_line(words);
    json_str(j, json_get(j, a, "kind"), kind, sizeof kind); json_str(j, json_get(j, a, "country"), cc, sizeof cc);
    for (char *c = cc; *c; c++) *c = (char)toupper((unsigned char)*c);
    if (strlen(cc) != 2 || !isupper((unsigned char)cc[0]) || !isupper((unsigned char)cc[1])) cc[0] = 0;
    if (!atomic_load(&begun)) { no(b, "there is no radio on this speaker"); return; }
    if (!strcmp(act, "stop")) {
        if (src_stop()) puts_(b, "{\"stopped\":true}"); else no(b, "no radio plays; other music has its own tool");
    } else if (!strcmp(act, "next") || !strcmp(act, "previous")) {
        pthread_mutex_lock(&R.lock); int on = R.want; pthread_mutex_unlock(&R.lock);
        if (!on) { no(b, "no radio plays"); return; }
        if (!src_skip(*act == 'n' ? 1 : -1)) { no(b, "the last search found only this station: search for something else"); return; }
        n = settled(9000, l, &s, why, sizeof why); told(b, n, &s, why);
    } else if (!strcmp(act, "keep")) {              /* "save this station" */
        pthread_mutex_lock(&R.lock); int on = R.want && R.n; if (on) s = R.list[R.at]; pthread_mutex_unlock(&R.lock);
        if (!on) no(b, "no radio plays"); else if (star(&s, why, sizeof why)) no(b, why);
        else { puts_(b, "{\"favourite\":"); put_json(b, s.name); puts_(b, "}"); }
    } else if (!strcmp(act, "play")) {
        char q[100]; fold(words, q, sizeof q); int fav = !q[0] || strstr(q, "favourite") || strstr(q, "favorite"), at = -1;
        pthread_mutex_lock(&R.lock);
        if (!q[0] && R.last.id[0]) s = R.last, at = 0;              /* "play the radio": the last one, else a favourite */
        else if (R.nfav && (fav || (!cc[0] && strcmp(kind, "genre")))) {
            at = fav_named(words); if (at < 0 && fav) at = 0;
            if (at >= 0) s = R.fav[at];
        }
        pthread_mutex_unlock(&R.lock);
        if (at >= 0) { start(&s, 1, 0); n = settled_one(&s, l, why, sizeof why); told(b, n, &s, why); return; }
        if (fav) { no(b, "there is no favourite station yet: ask which station or kind of music to play"); return; }
        if (!(all = calloc(LIST_MAX, sizeof *all))) { no(b, "out of memory"); return; }
        n = find(words, kind, cc, all, LIST_MAX, l);
        if (limit_stopped(l)) no(b, "it was stopped");
        else if (n < 0) no(b, "the directory of radio stations cannot be reached");
        else if (!n) no(b, "no station was found that this speaker can play; try the station's name alone, or a kind of music");
        else { start(all, n, 0); n = settled(12000, l, &s, why, sizeof why); told(b, n, &s, why); }
        free(all);
    } else no(b, "action is play, stop, next, previous or keep");
}

/* ---------------------------------------------------------------- the page */

void radio_page(struct buf *b)
{
    pthread_mutex_lock(&R.lock);
    putf(b, "{\"running\":%s,\"state\":\"%s\",\"aac\":%s,\"station\":", atomic_load(&begun) ? "true" : "false", states[R.state], atomic_load(&begun) && aac_stream_usable() ? "true" : "false");
    if (R.n && R.state != OFF) put_station(b, &R.list[R.at], 0); else puts_(b, "null");
    puts_(b, ",\"why\":"); put_json(b, R.state == FAILED ? R.why : "");
    puts_(b, ",\"favourites\":[");
    for (int i = 0; i < R.nfav; i++) { if (i) puts_(b, ","); put_station(b, &R.fav[i], 0); }
    putf(b, "],\"search\":{\"seq\":%d,\"busy\":%s,\"words\":", R.page.seq, R.page.busy ? "true" : "false"); put_json(b, R.page.words);
    puts_(b, ",\"why\":"); put_json(b, R.page.why); puts_(b, ",\"stations\":[");
    for (int i = 0; i < R.page.n; i++) { if (i) puts_(b, ","); put_station(b, &R.page.s[i], 0); }
    puts_(b, "]}}");
    pthread_mutex_unlock(&R.lock);
}

struct job { char words[80]; struct station s; };
static void *search_thread(void *arg)
{
    struct job *k = arg; struct station *l = calloc(LIST_MAX, sizeof *l);
    int n = l ? find(k->words, "", "", l, LIST_MAX, NULL) : -1;
    pthread_mutex_lock(&R.lock);
    R.page.n = n > 0 ? n : 0; if (n > 0) memcpy(R.page.s, l, sizeof *l * (size_t)n);
    snprintf(R.page.why, sizeof R.page.why, "%s", n < 0 ? "The directory of radio stations cannot be reached now." : n ? "" : "No station found that this Echo can play.");
    R.page.busy = 0; R.page.seq++;
    pthread_mutex_unlock(&R.lock);
    free(l); free(k);
    return NULL;
}
static void *play_thread(void *arg) { struct job *k = arg; char why[160]; settled_one(&k->s, NULL, why, sizeof why); free(k); return NULL; }

int radio_page_do(const char *what, char *err, size_t cap)
{
    const char *sp = strchr(what, ' '), *arg = sp ? sp + 1 : ""; size_t l = sp ? (size_t)(sp - what) : strlen(what); char id[40]; struct station s; int found = 0, fav = -1;
#define IS(w) (l == sizeof w - 1 && !memcmp(what, w, l))
    if (!atomic_load(&begun)) { snprintf(err, cap, "the radio works when the Echo answers directly"); return -1; }
    if (IS("stop")) { src_stop(); return 0; }
    struct job *k = calloc(1, sizeof *k); pthread_t t;
    if (!k) { snprintf(err, cap, "out of memory"); return -1; }
    if (IS("search")) {
        snprintf(k->words, sizeof k->words, "%s", arg); one_line(k->words);
        pthread_mutex_lock(&R.lock);
        int busy = R.page.busy; if (!busy && k->words[0]) { R.page.busy = 1; R.page.n = 0; R.page.why[0] = 0; snprintf(R.page.words, sizeof R.page.words, "%s", k->words); }
        pthread_mutex_unlock(&R.lock);
        if (busy || !k->words[0]) { snprintf(err, cap, busy ? "the last search still runs" : "type a station, a kind of music or a town"); free(k); return -1; }
        if (pthread_create(&t, NULL, search_thread, k)) { pthread_mutex_lock(&R.lock); R.page.busy = 0; pthread_mutex_unlock(&R.lock); free(k); snprintf(err, cap, "out of memory"); return -1; }
        pthread_detach(t);
        return 0;
    }
    snprintf(id, sizeof id, "%.*s", (int)strcspn(arg, " "), arg);
    pthread_mutex_lock(&R.lock);            /* only stations the Echo found itself: the page names them by id, never by address */
    for (int i = 0; i < R.nfav && !found; i++) if (!strcmp(R.fav[i].id, id)) { s = R.fav[i]; found = 1; fav = i; }
    for (int i = 0; i < R.page.n && !found; i++) if (!strcmp(R.page.s[i].id, id)) { s = R.page.s[i]; found = 1; }
    for (int i = 0; i < R.n && !found; i++) if (!strcmp(R.list[i].id, id)) { s = R.list[i]; found = 1; }
    if (IS("name") && fav >= 0) { const char *n = strchr(arg, ' '); snprintf(R.fav[fav].own, sizeof R.fav[fav].own, "%s", n ? n + 1 : ""); one_line(R.fav[fav].own); }
    pthread_mutex_unlock(&R.lock);
    int rc = 0;                             /* (S is read where FOUND only) */
    if (!found) { snprintf(err, cap, "that station is not known any more: search again"); rc = -1; }
    else if (IS("play")) { k->s = s; start(&s, 1, 0); if (!pthread_create(&t, NULL, play_thread, k)) { pthread_detach(t); return 0; } snprintf(err, cap, "out of memory"); rc = -1; }
    else if (IS("star")) rc = star(&s, err, cap);
    else if (IS("unstar")) unstar(id);
    else if (IS("name") && fav >= 0) save();
    else { snprintf(err, cap, "bad request"); rc = -1; }
#undef IS
    free(k);
    return rc;
}

void radio_begin(void)
{
    static const struct music_source src = { "radio", src_pause, src_stop, src_button, src_skip, src_volume, src_unyield };
    pthread_t t;
    if (atomic_load(&begun)) return;
    cond_mono(&R.cond); load();
    if ((R.src = music_register(&src)) < 0 || pthread_create(&t, NULL, player, NULL)) { fprintf(stderr, "radio: not started\n"); return; }
    pthread_detach(t);
    atomic_store(&begun, 1);
}
