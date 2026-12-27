/* Internet radio's inside (src/hassmic/direct_radio.c, direct_player.c), under ASan, with stand-ins for the network and the core: what a
 * stream is told by, playlists, the titles between the audio, what a call does to it, and rubbish of every kind. */
#define _GNU_SOURCE
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#include <assert.h>
#include "../../src/hassmic/direct_player.c"
#define now_ms radio_now_ms                /* (both files in one here) */
#undef AGENT
#include "../../src/hassmic/direct_radio.c"

pthread_mutex_t core_lock = PTHREAD_MUTEX_INITIALIZER;
_Atomic unsigned log_topics_mask;
static atomic_int call = CALL_NOBODY, call_state = CALL_IDLE, music, opened, wrote;
static uint8_t *mp3; static size_t nmp3;
int call_claimed(void) { return atomic_load(&call); }
int core_call_status(char *peer, size_t cap) { (void)peer; (void)cap; return atomic_load(&call_state); }
int music_register(const struct music_source *s) { (void)s; return 3; }
void core_music(int src, int on) { assert(src == 3 && pthread_mutex_trylock(&R.lock) == 0); pthread_mutex_unlock(&R.lock); atomic_store(&music, on); }
int core_music_do(const char *what) { (void)what; return 0; }
int radio_open(unsigned rate, unsigned ch) { assert(rate == 24000 && ch == 2); atomic_store(&opened, 1); return 0; }
int radio_write(const void *d, size_t n) { (void)d; atomic_fetch_add(&wrote, (int)n); usleep(2000); return 0; }
long long radio_queued_us(void) { return 0; }
void radio_close(void) { atomic_store(&opened, 0); }
int duck_active(void) { return 0; }
static _Atomic float ring = -1; static atomic_int heard;       /* an alarm's: what its station is multiplied by, and how often it was heard */
float core_ring_music(int sound) { atomic_fetch_add(&heard, sound); return atomic_load(&ring); }
float duck_gain(void) { return 1; }
int speed_now(void) { return 150; }          /* (of an episode; no station is touched by it) */
void duck_sleep(int s) { (void)s; }
int duck_sleep_left(void) { return 0; }
void music_duck(int16_t *s, size_t n, unsigned r, float *g, float t) { (void)s; (void)n; (void)r; (void)g; (void)t; }
void musiclight_feed(const int16_t *p, size_t n, int c, unsigned r, long long d) { (void)p; (void)n; (void)c; (void)r; (void)d; }
int clock_zone_country(const char *z, char cc[3]) { (void)z; strcpy(cc, "CA"); return 1; }
void log_private(const char *f, ...) { (void)f; }
const char *log_unnamed(char *b, size_t cap, const char *t, const char *n) { (void)n; snprintf(b, cap, "%s", t); return b; }
void http_line_drop(struct http_line *l) { (void)l; }
int statefile_write(const char *p, mode_t m, const void *d, size_t n) { (void)p; (void)m; (void)d; (void)n; return 0; }
int aac_stream_usable(void) { return 0; }
struct aac_stream *aac_stream_open(void) { return NULL; }
void aac_stream_close(struct aac_stream *s) { (void)s; }
unsigned aac_stream_frame(struct aac_stream *s, const uint8_t *a, size_t n, int16_t *o, size_t cap, unsigned *c, unsigned *r) { (void)s; (void)a; (void)n; (void)o; (void)cap; (void)c; (void)r; return 0; }
int http_join(const char *base, const char *ref, char *out, size_t cap) { if (strstr(ref, "file:")) return -1; return snprintf(out, cap, "%s%s", strstr(ref, "://") ? "" : base, ref) < (int)cap ? 0 : -1; }
/* the station: the test file over and over */
int http_run(struct http *r, char *err, size_t cap)
{
    snprintf(err, cap, "none");
    if (strstr(r->url, "radio-browser") || strstr(r->url, "127.0.0.1")) return HTTP_FAILED;
    r->field(r->arg, "", ""); r->field(r->arg, "Content-Type", "audio/mpeg");
    if (r->head(r->arg, 200, -1)) return HTTP_ENDED;
    while (!*r->stop) if (r->data(r->arg, mp3, nmp3)) return HTTP_ENDED;
    return HTTP_CANCELLED;
}

static void until(int (*f)(void), const char *what) { for (int i = 0; i < 800; i++) { if (f()) return; usleep(10000); } fprintf(stderr, "timeout: %s\n", what); exit(1); }
static int sounds(void) { return atomic_load(&music) && atomic_load(&opened); }
static int silent(void) { return !atomic_load(&music) && !atomic_load(&opened) && !atomic_load(&fetchers); }
static struct stream *blank(void) { struct stream *s = calloc(1, sizeof *s); s->live = 1; s->ring = malloc(RING); pthread_mutex_init(&s->m, NULL); mono_cond(&s->c); atomic_store(&s->refs, 1); strcpy(s->from, "http://a/"); return s; }
static int first_of(const char *text, char *out, size_t cap) { struct stream *s = blank(); put(&s->list, text, strlen(text)); int r = list_first(s, out, cap); stream_free(s); return r; }

int main(void)
{
    char out[HTTP_URL_MAX], a[200]; FILE *f = fopen("testdata/sine440_24k.mp3", "rb"); assert(f);
    mp3 = malloc(1 << 20); nmp3 = fread(mp3, 1, 1 << 20, f); fclose(f); assert(nmp3 > 3000);
    while (nmp3 < 20000) { memcpy(mp3 + nmp3, mp3, nmp3); nmp3 *= 2; }

    assert(looks_like(mp3 + 700, 4096) == K_MP3 && looks_like((const uint8_t *)" \n#EXTM3U\n", 11) == K_LIST && looks_like((const uint8_t *)"[playlist]\n", 11) == K_LIST);
    assert(looks_like((const uint8_t *)"OggS\0\0\0\0\0\0", 10) == K_UNKNOWN && looks_like((const uint8_t *)"<html>", 6) == K_UNKNOWN && !looks_like((const uint8_t *)"", 0));
    uint8_t adts[400] = { 0 }; for (int i = 0; i < 2; i++) { uint8_t h[7] = { 0xff, 0xf1, 0x50, 0x80, 0x12, 0xdf, 0xfc }; memcpy(adts + i * 150, h, 7); }
    assert(adts_len(adts) == 150 && looks_like(adts, sizeof adts) == K_AAC);
    assert(!first_of("#EXTM3U\r\n#EXTINF:-1,x\r\n  http://b/x?a=1  \r\n", out, sizeof out) && !strcmp(out, "http://b/x?a=1"));
    assert(!first_of("\xef\xbb\xbf[playlist]\nTitle1=x\nFile1=/live\n", out, sizeof out) && !strcmp(out, "http://a//live"));
    assert(first_of("#EXTM3U\n#EXT-X-STREAM-INF:1\nx.m3u8\n", out, sizeof out) == -2 && first_of("[playlist]\nFile1=\n", out, sizeof out) == -1 && first_of("file:///etc/passwd", out, sizeof out) == -1);
    printf("ok   what a stream is, playlists\n");

    fold("  R\xc3\xa9seau \xe2\x99\xa5 'L'Ann\xc3\xa9""e' ONE.fm ", a, sizeof a); assert(!strcmp(a, "reseau \xe2\x99\xa5 lannee 1 fm"));
    struct want w; want_of(&w, "the radio station", ""); assert(w.s.n == 3); want_of(&w, "CBC Radio One", ""); assert(w.s.n == 2 && !strcmp(w.s.word[1], "1"));
    printf("ok   words\n");

    /* the titles out, whatever the pieces: the audio comes through whole, but the tag it begins with */
    size_t tag = 10 + mp3[9]; assert(!memcmp(mp3, "ID3", 3) && mp3_header(mp3 + tag));
    for (size_t piece = 1; piece < 5000; piece = piece * 3 + 1) {
        struct stream *s = blank(); struct buf in = { 0 }; on_field(s, "", ""); on_field(s, "icy-metaint", "700"); on_field(s, "content-type", "audio/mpeg"); assert(!on_head(s, 200, -1));
        for (size_t i = 0; i < 5600; i += 700) { put(&in, mp3 + i, 700); put(&in, i % 1400 ? "\1StreamTitle='x'" : "\0", i % 1400 ? 17 : 1); }
        for (size_t i = 0; i < in.n; i += piece) assert(!on_data(s, in.p + i, in.n - i < piece ? in.n - i : piece));
        assert(s->decided == K_MP3 && s->n == 5600 - tag && !memcmp(s->ring, mp3 + tag, s->n)); buf_free(&in); stream_free(s);
    }
    printf("ok   titles between the audio\n");

    /* rubbish: nothing read or written out of bounds (ASan), nothing that never ends */
    srand(7); struct player *p = calloc(1, sizeof *p); long decoded = 0; mp3dec_init(&p->mp3);
    for (int round = 0; round < 3000; round++) {
        struct stream *s = blank(); uint8_t junk[6000]; char m[20]; size_t n = (size_t)rand() % sizeof junk;
        for (size_t i = 0; i < n; i++) junk[i] = round % 3 ? (uint8_t)rand() : mp3[(i + (size_t)round) % nmp3] ^ (rand() % 50 ? 0 : (uint8_t)rand());
        if (round % 5 == 0 && n > 12) memcpy(junk, "[playlist]\n", 11);
        snprintf(m, sizeof m, "%d", rand() % 300 - 20); on_field(s, "", ""); on_field(s, "icy-metaint", m); on_field(s, "content-type", round % 2 ? "audio/mpeg" : "x"); on_head(s, 200, -1);
        for (size_t i = 0, k; i < n; i += k) { k = 1 + (size_t)rand() % 900; if (k > n - i) k = n - i; uint8_t *d = malloc(k); memcpy(d, junk + i, k); int end = on_data(s, d, k); free(d); if (end) break; }
        list_first(s, out, sizeof out); stream_free(s);
        for (int kind = K_MP3; kind <= K_AAC; kind++) {
            unsigned fr, ch, rate; memcpy(p->in, junk, n); p->n = n;
            for (int i = 0; p->n && i < 20000; i++) { size_t u = decode(p, kind, &fr, &ch, &rate); if (!u) break; if (u > p->n) u = p->n; decoded += fr; memmove(p->in, p->in + u, p->n - u); p->n -= u; assert(i < 19999); }
        }
        struct json j = { 0 }; struct found *h = calloc(1, sizeof *h); char t[700];
        snprintf(t, sizeof t, "[{\"stationuuid\":\"00000000-0000-4000-8000-000000000001\",\"name\":\"%.*s\",\"url\":\"http://a/%d\",\"codec\":\"MP3\",\"countrycode\":\"C%c\",\"clickcount\":%d}, 7, null, {\"name\":[]}]",
                 rand() % 200, "CBC Radio \\u00e9\\n One and very much more of it, on and on, until nobody reads it any longer, which directories full of stations have as well, and this one is no exception at all to that", rand(), 'A' + rand() % 60, rand());
        if (!json_parse(&j, t, strlen(t))) take(h, &w, &j);
        assert(h->n <= 1); json_free(&j); free(h);
    }
    free(p); assert(decoded > 0);
    printf("ok   rubbish\n");

    radio_begin(); struct tune st = { .id = "00000000-0000-4000-8000-000000000001", .name = "One", .url = "http://station/1" };
    player_start(&source, &st, 1, 0); until(sounds, "it plays");
    atomic_store(&call, CALL_DROPIN); atomic_store(&call_state, CALL_LIVE); src_pause(); until(silent, "a call pauses it");
    src_unyield(); usleep(200000); assert(silent());           /* another source ended during the call */
    atomic_store(&call_state, CALL_IDLE); src_unyield(); atomic_store(&call, CALL_NOBODY); until(sounds, "it comes back after the call");
    src_pause(); until(silent, "other music pauses it"); src_unyield(); usleep(200000); assert(silent() && !src_button(1));
    player_start(&source, &st, 1, 0); until(sounds, "it plays"); assert(src_stop() && !src_stop()); until(silent, "stop"); atomic_store(&call, CALL_DROPIN); src_pause(); atomic_store(&call, CALL_NOBODY); src_unyield(); usleep(200000); assert(silent());
    assert(src_button(1)); until(sounds, "the button goes on with it"); assert(src_button(0)); until(silent, "the button stops it");
    int n = atomic_load(&wrote); for (int i = 0; i < 60; i++) { player_start(&source, &st, 1, 0); usleep((useconds_t)(rand() % 20000)); if (i % 2) src_stop(); }
    src_stop(); until(silent, "after a storm of requests"); usleep(100000); int m = atomic_load(&wrote); usleep(300000); assert(atomic_load(&wrote) == m && m >= n);
    printf("ok   calls, other music, the button, many requests at once\n");

    assert(!atomic_load(&heard)); atomic_store(&ring, 0.5f); radio_wake(&st); until(sounds, "an alarm's station plays"); usleep(100000); assert(atomic_load(&heard) > 0);
    atomic_store(&ring, -1); until(silent, "it ends with the ring"); struct player_now now; player_now(&now); assert(now.state == PLAYER_OFF && !src_button(1));
    m = atomic_load(&wrote); radio_wake(&st); usleep(500000); assert(atomic_load(&wrote) == m && silent());      /* the ring was over before it came */
    struct buf kept = { 0 }; struct json j = { 0 }; struct tune back; radio_put(&kept, &st); assert(!json_parse(&j, kept.p, kept.n) && radio_get(&j, 0, &back) && !strcmp(back.url, st.url) && !strcmp(back.name, st.name)); json_free(&j); buf_free(&kept);
    printf("ok   an alarm's station: heard as long as it rings, and kept\nPASS\n");
    return 0;
}
