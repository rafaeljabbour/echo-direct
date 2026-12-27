/* What direct mode plays by itself: the one player behind internet radio (direct_radio.c), podcasts (direct_podcast.c) and sounds to sleep by
 * (direct_noise.c), which are made here.
 *
 * What plays: MP3, decoded by the minimp3 that plays Home Assistant's media (proto_esphome.c), and AAC in ADTS frames,
 * by the firmware's FFmpeg where it is there (a2dp_codecs.c); a station's also out of a list of short files (HLS, direct_hls.c).  Not Ogg, FLAC, video.
 *
 * Threads: the player sleeps until something is wanted; while it plays, a thread of its own fetches it into a bounded
 * ring.  Stopped, there is no connection and nothing runs.  A station is live: a pause ends the connection, and going on
 * connects again.  An episode is a file, with a place in it and an end: a pause, a drop and a jump all go on by asking
 * the server for the rest from a byte on, and it stands still while the Echo listens or speaks, where a station is only
 * quieter.  A jump of so many seconds is so many bytes by what the file took until here: right for a constant bitrate,
 * which 160 of 161 popular shows had (2026-12-26), and near it for the others.
 *
 * R.lock is a leaf: neither core_lock nor another music source's lock is taken under it (stop() comes with core_lock
 * held).  All that comes from the network is a stranger's: lengths checked, buffers bounded, no address in the home. */
#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "a2dp_codec.h"
#include "audio.h"
#include "call.h"
#include "core.h"
#include "direct_buf.h"
#include "direct_hls.h"
#include "direct_player.h"
#include "direct_speed.h"
#include "direct_stretch.h"
#include "duck.h"
#include "http.h"
#include "logread.h"
#include "musiclight.h"
#include "resample.h"
#include "settings.h"
#include "../third_party/minimp3.h"

#define AGENT "hassmic"                     /* (nothing about whose Echo it is) */
#define RING (256 * 1024)                   /* 16 s at 128 kbit/s: what a server sends ahead */
#define TRY_MAX 4                           /* stations tried for one request, when one does not play */
#define NOTHING_AFTER (128 * 1024)          /* so much of a stream without a sound in it is not one */
#define SOUND_MIN 328                       /* 1% of full scale: a sample of an alarm's station that somebody may wake by */
#define RESUME_MS (30 * 60 * 1000)          /* the button goes on with it so long after a stop */

static struct {
    pthread_mutex_t lock; pthread_cond_t cond;              /* cond: want or gen changed, or the state */
    int want, state, src;
    unsigned gen;                                           /* a request, a stop: what the player does is for the one it began with */
    const struct tune_source *of;
    struct tune list[TUNES_MAX]; int n, at, dir, tries;
    long long paused_at; int after_call, ask_call;          /* after_call: a call paused it; ask_call: the player looks whether that is over */
    char why[160];                                          /* PLAYER_FAILED: what the page and the AI are told */
} R = { .lock = PTHREAD_MUTEX_INITIALIZER, .src = -1 };
static atomic_int fetchers, begun;

static long long now_ms(void) { return limit_now(); }
static void cond_mono(pthread_cond_t *c) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(c, &a); pthread_condattr_destroy(&a); }
static void wait_ms(pthread_cond_t *c, pthread_mutex_t *m, int ms)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += ms / 1000; t.tv_nsec += ms % 1000 * 1000000L; if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
    pthread_cond_timedwait(c, m, &t);
}

/* ---------------------------------------------------------------- the stream: one station, fetched into a ring */

enum { K_UNKNOWN, K_MP3, K_AAC, K_LIST };
struct stream {
    atomic_int refs; volatile int stop;
    pthread_mutex_t m; pthread_cond_t c;
    int live; long long piece;              /* piece: of a station in HLS, the file that comes next (hls_run) */
    uint8_t *ring; size_t head, n;          /* m */
    long long tail, size;                   /* m.  a file's: the byte that comes next into the ring, and how many it has (0: not known) */
    int kind, over, ended, dropped, sound;  /* m.  over: nothing more comes, WHY says why, or it ENDED; dropped: between two connections; sound: the player heard some */
    char why[160];
    char url[HTTP_URL_MAX], from[HTTP_URL_MAX]; int away;
    /* the fetcher's own, of the answer that runs */
    int status, ok, type, metaint, until_meta, meta, bad; long long got, skip;      /* skip: bytes that are not for us: a tag, or what was heard already */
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
    struct stream *s = arg; long long from = s->tail;
    s->ok = status == 200 || (status == 206 && from); s->skip = 0;
    if (!s->live && s->ok) {
        if (status == 200) s->skip = from;              /* (one that sends no parts: all of it again) */
        pthread_mutex_lock(&s->m); s->size = length < 0 ? 0 : status == 200 ? length : from + length; pthread_mutex_unlock(&s->m);
    }
    s->status = status; s->until_meta = s->metaint; s->meta = 0; s->nfirst = 0; s->decided = K_UNKNOWN; s->list.n = 0;
    return !s->ok;
}
static int ring_put(struct stream *s, const uint8_t *p, size_t n)      /* waits while it is full; nonzero: the player went */
{
    pthread_mutex_lock(&s->m);
    while (n && !stop_is(&s->stop)) {
        size_t room = RING - s->n, at = (s->head + s->n) % RING, k = room < n ? room : n;
        if (!k) { wait_ms(&s->c, &s->m, 200); continue; }
        if (k > RING - at) k = RING - at;
        memcpy(s->ring + at, p, k); s->n += k; s->got += (long long)k; s->tail += (long long)k; p += k; n -= k;
        pthread_cond_broadcast(&s->c);
    }
    pthread_mutex_unlock(&s->m);
    return stop_is(&s->stop);
}
static int decide(struct stream *s, int last)       /* what the first bytes are (LAST: there are no more); nonzero: nothing for us */
{
    /* a tag before the sound, its picture often larger than all we wait for: over it, not through it */
    while (s->nfirst > 10 && !memcmp(s->first, "ID3", 3)) {
        const uint8_t *f = s->first; size_t l = 10 + ((size_t)(f[6] & 127) << 21 | (size_t)(f[7] & 127) << 14 | (size_t)(f[8] & 127) << 7 | (f[9] & 127)) + (f[5] & 16 ? 10 : 0), k = l < s->nfirst ? l : s->nfirst;
        pthread_mutex_lock(&s->m); s->tail += (long long)l; pthread_mutex_unlock(&s->m);
        memmove(s->first, s->first + k, s->nfirst - k); s->nfirst -= k; s->skip = (long long)(l - k); s->type = K_MP3;
        if (!last) return 0;
    }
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
    if (s->skip) {
        size_t k = s->skip < (long long)n ? (size_t)s->skip : n; s->skip -= (long long)k; p += k; n -= k;
        if (!n) return 0;
    }
    if (s->decided == K_LIST) { put(&s->list, p, n); return s->list.n > 16384 || s->list.bad; }
    if (s->decided) return ring_put(s, p, n);
    size_t k = sizeof s->first - s->nfirst; if (k > n) k = n;
    memcpy(s->first + s->nfirst, p, k); s->nfirst += k;
    return s->nfirst < sizeof s->first ? 0 : decide(s, 0) ? 1 : n > k ? audio(s, p + k, n - k) : 0;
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

static int hls_sound(void *arg, const uint8_t *p, size_t n) { struct stream *s = arg; return audio(s, p, n) || s->decided == K_LIST; }
/* its list is at FROM.  As fetch_once */
static int hls_once(struct stream *s)
{
    on_field(s, "", ""); s->decided = K_UNKNOWN; s->nfirst = 0; s->skip = 0;
    int rc = hls_run(s->from, &s->piece, &(struct hls_to){ .stop = &s->stop, .agent = AGENT, .away = s->away, .sound = hls_sound, .arg = s }, s->why, sizeof s->why);
    if (rc != HLS_OVER) return rc;
    snprintf(s->why, sizeof s->why, "it sends a kind of audio the Echo cannot play");
    return -1;
}

/* Connects until told to stop: 0 it dropped (try again), 1 all of it came, -1 it will never play (WHY) */
static int fetch_once(struct stream *s)
{
    char err[200] = "", part[48]; const char *const parts[] = { part, NULL }; char *url = malloc(HTTP_URL_MAX); int rc = -1;
    if (!url) { snprintf(s->why, sizeof s->why, "out of memory"); return -1; }
    snprintf(url, HTTP_URL_MAX, "%s", s->url);
    for (int hop = 0; !stop_is(&s->stop); hop++) {
        snprintf(part, sizeof part, "Range: bytes=%lld-", s->tail);
        s->from[0] = 0; s->status = 0; s->ok = 0; s->bad = 0; s->decided = K_UNKNOWN; s->nfirst = 0; s->list.n = 0;
        struct http r = { .url = url, .agent = AGENT, .headers = !s->live && s->tail ? parts : NULL, .redirects = 10, .verify = 1, .away = s->away, .icy = s->live, .connect_s = 6, .low_s = 15, .low_bytes = 1,
                          .stop = &s->stop, .head = on_head, .data = on_data, .field = on_field, .arg = s, .from = s->from, .from_cap = HTTP_URL_MAX };
        int h = http_run(&r, err, sizeof err);
        if (stop_is(&s->stop)) break;
        if (h == HTTP_OK && s->ok && !s->decided && s->nfirst && decide(s, 1) && stop_is(&s->stop)) break;       /* (a playlist shorter than what decide waits for) */
        if (!s->live && s->status == 416 && s->tail) { rc = 1; break; }         /* (nothing left after it) */
        if (s->status && !s->ok) { snprintf(s->why, sizeof s->why, "it answers with HTTP %d", s->status); rc = s->status >= 500 || s->status == 429 ? 0 : -1; break; }
        if (s->bad) { snprintf(s->why, sizeof s->why, "it sends a kind of audio the Echo cannot play"); break; }
        if (!s->live && h == HTTP_OK && s->ok && s->decided && s->decided != K_LIST) { rc = 1; break; }
        if (s->decided != K_LIST) { snprintf(s->why, sizeof s->why, h == HTTP_FAILED ? "no connection (%.120s)" : "it ended", err); rc = 0; break; }
        int l = hop < 3 ? list_first(s, url, HTTP_URL_MAX) : -1;
        if (l == -2 && s->live) { rc = hls_once(s); break; }
        if (l) { snprintf(s->why, sizeof s->why, l == -2 ? "it sends a kind of file the Echo cannot play (HLS)" : "its playlist names no station"); break; }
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
    while (!stop_is(&s->stop)) {
        long long from = now_ms(), had = s->got; int rc = fetch_once(s);
        if (stop_is(&s->stop)) break;
        pthread_mutex_lock(&s->m);
        int sound = s->sound; if (s->got > had && (!s->live || now_ms() - from > 20LL * unit)) fails = 0;       /* (a file came nearer to its end) */
        if (rc || fails >= (sound ? (int)(sizeof wait / sizeof *wait) : 1)) { s->over = 1; s->ended = rc == 1; pthread_cond_broadcast(&s->c); pthread_mutex_unlock(&s->m); break; }
        s->dropped = 1; pthread_cond_broadcast(&s->c);
        pthread_mutex_unlock(&s->m);
        LOGT(LOG_MUSIC, "radio: it dropped, connecting again in %d s\n", wait[fails]);
        long long until = now_ms() + (long long)wait[fails++] * unit;
        while (!stop_is(&s->stop) && now_ms() < until) usleep(unit < 1000 ? 5000 : 100000);
    }
    atomic_fetch_sub(&fetchers, 1);
    stream_free(s);
    return NULL;
}
static struct stream *stream_open(const struct tune *t_, int live)
{
    struct stream *s; pthread_t t; pthread_attr_t a;
    for (int i = 0; i < 40 && atomic_load(&fetchers) > 3; i++) usleep(100000);          /* those that hang in a name's lookup */
    if (atomic_load(&fetchers) > 3 || !(s = calloc(1, sizeof *s))) return NULL;
    pthread_mutex_init(&s->m, NULL); cond_mono(&s->c); atomic_store(&s->refs, 2);
    snprintf(s->url, sizeof s->url, "%s", t_->url); s->live = live; s->piece = -1; s->away = !getenv("HASSMIC_RADIO_DIRECTORY"); if (!live) s->tail = t_->at.byte;
    s->ring = malloc(RING);
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 * 1024);
    atomic_fetch_add(&fetchers, 1);
    if (!s->ring || pthread_create(&t, &a, fetcher, s)) { atomic_fetch_sub(&fetchers, 1); atomic_store(&s->refs, 1); stream_free(s); s = NULL; }
    pthread_attr_destroy(&a);
    return s;
}
static void stream_close(struct stream *s)
{
    pthread_mutex_lock(&s->m); stop_set(&s->stop, 1); pthread_cond_broadcast(&s->c); pthread_mutex_unlock(&s->m);
    stream_free(s);
}

/* ---------------------------------------------------------------- the player */

static int stale(unsigned gen) { pthread_mutex_lock(&R.lock); int s = !R.want || R.gen != gen; pthread_mutex_unlock(&R.lock); return s; }
static void placed(unsigned gen, const struct tune *t)
{
    pthread_mutex_lock(&R.lock); if (R.gen == gen) R.list[R.at].at = t->at; pthread_mutex_unlock(&R.lock);
}
static void state_set(unsigned gen, int state)
{
    pthread_mutex_lock(&R.lock);
    if (R.gen == gen && R.want && R.state != state) { R.state = state; pthread_cond_broadcast(&R.cond); }
    pthread_mutex_unlock(&R.lock);
}
struct player { struct stretch voice; unsigned gen; uint8_t in[16384]; size_t n; mp3dec_t mp3; struct aac_stream *aac; int16_t pcm[8192], st[8192]; float g; unsigned rate; int open, still, dark, wakes; };       /* still: silent under the assistant, not only quieter; dark: the ring does not dance to it; wakes: tune_source.wakes */

static int stops(const struct player *p, unsigned gen) { return stale(gen) || (p->wakes && core_ring_music(0) < 0); }
static void out_close(struct player *p) { if (p->open) radio_close(); p->open = 0; }
static int out(struct player *p, const int16_t *pcm, unsigned frames, unsigned ch, unsigned rate, unsigned gen)       /* nonzero: no output */
{
    if (p->still) while (p->g == 0 && duck_active() && !stale(gen)) { out_close(p); usleep(20000); }
    if (p->open && p->rate != rate) out_close(p);
    if (!p->open) { if (radio_open(rate, 2)) return -1; p->open = 1; p->rate = rate; if (!p->still) p->g = p->wakes ? 0 : duck_gain(); }
    float to = p->wakes ? core_ring_music(0) : p->still && duck_active() ? 0 : duck_gain();
    int16_t *o = p->st; int sound = 0;
    for (unsigned i = 0; i < frames; i++) { o[2 * i] = pcm[i * ch]; o[2 * i + 1] = pcm[i * ch + (ch == 2)]; }
    if (p->wakes) { for (unsigned i = 0; i < frames * 2 && !sound; i++) sound = abs(o[i]) >= SOUND_MIN; if (to < 0) to = 0; }
    music_duck(o, frames, rate, &p->g, to);
    while (radio_queued_us() > 120000 && !stops(p, gen)) usleep(5000);         /* a little ahead only: a pause and the duck are heard at once */
    if (stops(p, gen)) return 0;
    if (!p->dark) musiclight_feed(o, frames, 2, rate, radio_queued_us());
    if (radio_write(o, frames * 4) < 0) return -1;
    if (sound) core_ring_music(1);
    return 0;
}
/* An episode's or a chapter's sound at the speed that is set (direct_speed.h).  Its place is counted before this, so it is one in the file, however fast that is heard */
static int voice_out(void *arg, const int16_t *pcm, size_t frames) { struct player *p = arg; return out(p, pcm, (unsigned)frames, (unsigned)p->voice.ch, (unsigned)p->voice.rate, p->gen); }
static int out_voice(struct player *p, unsigned frames, unsigned ch, unsigned rate, unsigned gen)
{
    if (ch > 2) return out(p, p->pcm, frames, ch, rate, gen);
    p->gen = gen;
    if (p->voice.rate != (int)rate || p->voice.ch != (int)ch) { if (stretch_end(&p->voice, voice_out, p)) return -1; stretch_begin(&p->voice, (int)rate, (int)ch); }
    return stretch_put(&p->voice, p->pcm, frames, speed_now(), voice_out, p);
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

static void sounded(unsigned gen)           /* its first sound */
{
    struct tune t; const struct tune_source *of = NULL;
    pthread_mutex_lock(&R.lock); if (R.gen == gen && R.n) { t = R.list[R.at]; of = R.of; } pthread_mutex_unlock(&R.lock);
    if (of && of->began) of->began(&t);
}
/* one that is made here (tune_source.make), until something else is wanted: 1 it played, 0 there is no speaker.  The ring stays dark: it is for the night */
static int play_made(struct player *p, const struct tune *t, const struct tune_source *of, unsigned gen, char *why, size_t cap)
{
    enum { AT_ONCE = 2048 }; int played = 0;
    p->still = p->wakes = 0; p->dark = 1; p->g = duck_gain();
    for (int first = 1; !stale(gen); first = 0) {
        of->make(t, first, p->pcm, AT_ONCE);
        if (out(p, p->pcm, AT_ONCE, 1, NOISE_RATE, gen)) { snprintf(why, cap, "the speaker is not free"); break; }
        if (!played) { played = 1; core_music(R.src, 1); sounded(gen); state_set(gen, PLAYER_PLAYING); }
    }
    return played;
}
/* One of them until it ends or something else is wanted: 1 it played, 0 it never did, 2 it came to its end.  Why it
 * stopped into WHY; T->at goes along */
static int play(struct player *p, struct tune *t, const struct tune_source *of, unsigned gen, char *why, size_t cap)
{
    const struct place from = t->at; long long upto = from.byte, base = -1, kept = now_ms(); double ms = 0; int last = 0;
    struct stream *s = stream_open(t, of->live); int played = 0, filling = 1, kind = 0; long long first = 0, dry = 0; size_t silent = 0;
    if (!s) { snprintf(why, cap, "too many connections still end; try again in a minute"); return 0; }
    p->n = 0; p->aac = NULL; stretch_begin(&p->voice, STRETCH_RATE, 2); p->still = !of->live; p->dark = p->wakes = of->wakes; p->g = p->wakes || duck_active() ? 0 : 1;
    while (!stops(p, gen)) {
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
        size_t left = s->n; int ended = s->ended; upto = s->tail - (long long)s->n; t->at.size = s->size;
        pthread_mutex_unlock(&s->m);
        if (!filling && !left && !got) {                /* ran dry */
            if (!dry) dry = now_ms();
            if (over && ended && p->n && !last) last = 1;           /* what the decoder held back for want of more */
            else if (over) { if (ended && played) { played = 2; stretch_end(&p->voice, voice_out, p); } break; }
            else if (now_ms() - dry > 400) { filling = 1; first = 0; }
        }
        if (filling || (!got && !last)) {
            if (over && filling && !left) break;
            if (played && dry && now_ms() - dry > 1500) { state_set(gen, PLAYER_AGAIN); out_close(p); }
            else if (played && dropped && !left) state_set(gen, PLAYER_AGAIN);
            continue;
        }
        dry = 0;
        /* whole frames as long as there is enough behind them for the decoder to be sure of the next */
        for (int more = 1; more && !stops(p, gen); ) {
            unsigned frames, ch = 0, rate = 0; size_t need = kind == K_MP3 && !over ? 4096 : 0;
            if (p->n <= need) break;
            size_t used = decode(p, kind, &frames, &ch, &rate);
            if (!used) { if (p->n < sizeof p->in) break; used = p->n / 2; }
            if (used > p->n) used = p->n;
            memmove(p->in, p->in + used, p->n - used); p->n -= used;
            if (base < 0 && frames) base = upto - (long long)(p->n + used);
            if (!frames) { silent += used; more = silent < NOTHING_AFTER; continue; }
            silent = 0;
            if (rate < 8000 || rate > 48000) { more = 0; silent = NOTHING_AFTER; continue; }
            if (!played) {
                played = 1;
                pthread_mutex_lock(&s->m); s->sound = 1; pthread_mutex_unlock(&s->m);
                core_music(R.src, 1);                   /* the other music pauses */
                sounded(gen);
            }
            state_set(gen, PLAYER_PLAYING);
            if (!of->live) {
                ms += frames * 1000.0 / rate; t->at.ms = from.ms + (long long)ms; t->at.byte = upto - (long long)p->n;
                if (ms > 1000) t->at.rate = (int)((double)(t->at.byte - base) * 1000 / ms);
                placed(gen, t);
                if (of->left && now_ms() - kept > 60000) { kept = now_ms(); of->left(t, 0); }          /* (a power cut) */
            }
            if (of->live ? out(p, p->pcm, frames, ch, rate, gen) : out_voice(p, frames, ch, rate, gen)) { snprintf(why, cap, "the speaker is not free"); goto end; }
        }
        if (silent >= NOTHING_AFTER) { snprintf(why, cap, "there is no sound the Echo can play in it"); goto end; }
    }
    pthread_mutex_lock(&s->m); snprintf(why, cap, "%s", s->why); pthread_mutex_unlock(&s->m);
end:
    stream_close(s); aac_stream_close(p->aac); p->aac = NULL;
    return played;
}

static int same_name(const char *a, const char *b) { while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++; return !*a && !*b; }
static int step(int dir)                    /* R.lock held: the next station of another name in the list, or the next episode; 0 there is none */
{
    if (!R.of->live) { int i = R.at + dir; if (i < 0 || i >= R.n) return 0; R.at = i; return 1; }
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
static void go_locked(void) { R.want = 1; R.gen++; R.tries = TRY_MAX; R.paused_at = 0; R.after_call = 0; R.state = PLAYER_TUNING; pthread_cond_broadcast(&R.cond); }     /* R.lock held: the one it was */
static void *player(void *arg)
{
    struct player *p = NULL; int on = 0; (void)arg;
    for (;;) {
        struct tune st; unsigned gen; char why[160] = "";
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
        const struct tune_source *of = R.of; gen = R.gen; st = R.list[R.at]; R.state = PLAYER_TUNING; pthread_cond_broadcast(&R.cond);
        pthread_mutex_unlock(&R.lock);
        if (!p && !(p = calloc(1, sizeof *p))) snprintf(why, sizeof why, "out of memory");
        log_private("radio: %s", st.name);
        int played = !p ? 0 : of->make ? play_made(p, &st, of, gen, why, sizeof why) : play(p, &st, of, gen, why, sizeof why);
        if (played) on = 1;
        if (played && of->left) of->left(&st, played == 2);
        pthread_mutex_lock(&R.lock);
        if (R.gen == gen && of->wakes && core_ring_music(0) < 0) { R.want = 0; R.state = PLAYER_OFF; }
        if (R.gen != gen || !R.want) { pthread_mutex_unlock(&R.lock); if (p) out_close(p); continue; }
        if (played == 2) {
            memset(&R.list[R.at].at, 0, sizeof R.list[R.at].at);
            if (st.goes_on && step(1)) memset(&R.list[R.at].at, 0, sizeof R.list[R.at].at); else { R.want = 0; R.state = PLAYER_OFF; }
            pthread_cond_broadcast(&R.cond); pthread_mutex_unlock(&R.lock); usleep(150000); if (p) out_close(p);       /* (the last of it is in the speaker's queue) */
            continue;
        }
        /* one that never played: the next that was found, unless it was asked for by itself */
        if (!played && of->live && ++R.tries < TRY_MAX && R.tries < R.n) { R.at = (R.at + R.dir + R.n) % R.n; pthread_mutex_unlock(&R.lock); log_why("it does not play, the next one", why, st.url); continue; }
        R.want = 0; R.state = PLAYER_FAILED; snprintf(R.why, sizeof R.why, "%s", why); R.paused_at = played ? now_ms() : 0;        /* (the button tries again) */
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
    int ok = !R.want && R.n && !R.of->wakes && R.paused_at && now_ms() - R.paused_at < RESUME_MS;
    if (ok) go_locked();
    pthread_mutex_unlock(&R.lock);
    return ok;
}
/* another source took over, or a call began: after the call it is heard again, as a phone's music is */
static void src_pause(void)
{
    int call = call_claimed() != CALL_NOBODY;
    if (halt(call ? PLAYER_PAUSED : PLAYER_OFF, call ? now_ms() : 0)) { pthread_mutex_lock(&R.lock); R.after_call = call; pthread_mutex_unlock(&R.lock); }
    else if (!call) { pthread_mutex_lock(&R.lock); R.paused_at = 0; if (R.state == PLAYER_PAUSED) R.state = PLAYER_OFF; pthread_mutex_unlock(&R.lock); }        /* the button is the other's now */
}
static int src_stop(void)
{
    pthread_mutex_lock(&R.lock); R.after_call = 0; pthread_mutex_unlock(&R.lock);
    return halt(PLAYER_PAUSED, now_ms());
}
static int src_button(int resume) { return resume ? go_on() : src_stop(); }
static int src_skip(int dir)
{
    pthread_mutex_lock(&R.lock);
    int ok = R.want && step(dir);
    if (ok) { R.gen++; R.dir = dir; R.tries = 0; R.state = PLAYER_TUNING; pthread_cond_broadcast(&R.cond); }
    pthread_mutex_unlock(&R.lock);
    return ok;
}
static void src_unyield(void)
{
    pthread_mutex_lock(&R.lock); if (R.after_call) { R.ask_call = 1; pthread_cond_broadcast(&R.cond); } pthread_mutex_unlock(&R.lock);
}
static void src_volume(int percent) { (void)percent; }

void player_start(const struct tune_source *of, const struct tune *s, int n, int at)
{
    pthread_mutex_lock(&R.lock);
    memcpy(R.list, s, sizeof *s * (size_t)n); R.of = of; R.n = n; R.at = at; R.dir = 1; R.tries = 0; R.after_call = 0; R.paused_at = 0;
    R.want = 1; R.gen++; R.state = PLAYER_TUNING; R.why[0] = 0; pthread_cond_broadcast(&R.cond);
    pthread_mutex_unlock(&R.lock);
}
int player_more(const struct tune_source *of, const struct tune *s, int n, const char *id)
{
    int at = 0; while (at < n && strcmp(s[at].id, id)) at++;
    pthread_mutex_lock(&R.lock);
    int ok = at < n && R.n && R.of == of && !strcmp(R.list[R.at].id, id) && !strcmp(R.list[R.at].by, s[at].by);
    if (ok) { struct place p = R.list[R.at].at; memcpy(R.list, s, sizeof *s * (size_t)n); R.n = n; R.at = at; R.list[at].at = p; }
    pthread_mutex_unlock(&R.lock);
    return ok;
}
int player_settled(int ms, const struct limit *l, struct tune *s, char *why, size_t cap)
{
    long long until = limit_end(l, ms); int r = 0;
    pthread_mutex_lock(&R.lock);
    while (R.want && R.state == PLAYER_TUNING && now_ms() < until && !limit_stopped(l)) wait_ms(&R.cond, &R.lock, 100);
    if (R.state == PLAYER_PLAYING) r = 1; else if (R.state == PLAYER_FAILED) { r = -1; snprintf(why, cap, "%s", R.why); }
    if (R.n) *s = R.list[R.at];
    pthread_mutex_unlock(&R.lock);
    return r;
}

int music_do(const char *what) { pthread_mutex_lock(&core_lock); int ok = core_music_do(what); pthread_mutex_unlock(&core_lock); return ok; }
int player_stop(void) { duck_sleep(0); return src_stop(); }
static int waits(void) { return !R.want && R.n && !R.of->live && (R.state == PLAYER_PAUSED || R.state == PLAYER_FAILED); }      /* R.lock held: an episode that can go on, however long ago */
int player_skip(int dir)
{
    pthread_mutex_lock(&R.lock); int ok = waits() && step(dir); if (ok) go_locked(); pthread_mutex_unlock(&R.lock);
    return ok || src_skip(dir);
}
int player_go(void)
{
    pthread_mutex_lock(&R.lock); int ok = waits(); if (ok) go_locked(); pthread_mutex_unlock(&R.lock);
    return ok;
}
int player_seek(int secs)
{
    pthread_mutex_lock(&R.lock);
    int ok = 0;
    if (R.n && !R.of->live && (R.want || waits())) {
        struct place a = R.list[R.at].at;
        a.ms += secs * 1000LL; a.byte += (long long)secs * a.rate; if (a.ms <= 0 || a.byte <= 0) a.ms = a.byte = 0;
        ok = a.rate > 0 ? secs < 0 || !a.size || a.byte < a.size : !a.ms;       /* (to the beginning always) */
        if (ok) { R.list[R.at].at = a; if (R.want) go_locked(); }
    }
    pthread_mutex_unlock(&R.lock);
    return ok;
}
void player_now(struct player_now *n)
{
    pthread_mutex_lock(&R.lock);
    n->of = R.of; n->state = R.state; n->on = R.want; n->has = R.n > 0; if (R.n) n->tune = R.list[R.at];
    snprintf(n->why, sizeof n->why, "%s", R.state == PLAYER_FAILED ? R.why : "");
    pthread_mutex_unlock(&R.lock);
}
int player_begin(void)
{
    static const struct music_source src = { "radio", src_pause, src_stop, src_button, src_skip, src_volume, src_unyield };
    pthread_t t;
    if (atomic_load(&begun)) return 0;
    cond_mono(&R.cond);
    if ((R.src = music_register(&src)) < 0 || pthread_create(&t, NULL, player, NULL)) { fprintf(stderr, "radio: not started\n"); return -1; }
    pthread_detach(t);
    atomic_store(&begun, 1);
    return 0;
}
int player_ready(void) { return atomic_load(&begun); }
