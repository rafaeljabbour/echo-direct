/* What the Echo says when no voice can.
 *
 * With one key for everything, a key that is refused, a used up credit or an hour without the internet take the voice away as well, and with it the sentence that
 * says why.  So a few sentences of the Echo's own (direct_own_words.h: those without a place in them) are said once by the household's voice while all is well, and their
 * sound stays in state/direct-kept-<which>: Opus, about 4 kB a second, so the four are some 100 kB and at most 500.  Each is kept with what it was made by (the
 * voice, as its caller tells one from another, and the sentence): another voice, language or wording makes it anew, and until that is done the old one is still said,
 * which is better than two notes.  A new one takes the old one's place whole (statefile.h), so a full disk or a restart in the middle leaves what was there.
 * A file here is read like anything from outside: it may be cut or garbled. */
#include "direct_kept.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_own.h"
#include "direct_state.h"
#include "statefile.h"
#include "../third_party/monocypher.h"

/* libopus: linked from the stock firmware on the device (every model has the encoder), from the system on the PC */
typedef struct OpusEncoder OpusEncoder;
typedef struct OpusDecoder OpusDecoder;
OpusEncoder *opus_encoder_create(int32_t Fs, int channels, int application, int *error);
int32_t opus_encode(OpusEncoder *st, const int16_t *pcm, int frame_size, unsigned char *data, int32_t max_data_bytes);
int opus_encoder_ctl(OpusEncoder *st, int request, ...);
void opus_encoder_destroy(OpusEncoder *st);
OpusDecoder *opus_decoder_create(int32_t Fs, int channels, int *error);
int opus_decode(OpusDecoder *st, const unsigned char *data, int32_t len, int16_t *pcm, int frame_size, int decode_fec);
void opus_decoder_destroy(OpusDecoder *st);
enum { OPUS_APPLICATION_VOIP = 2048, OPUS_SET_BITRATE = 4002, OPUS_SET_SIGNAL = 4024, OPUS_SIGNAL_VOICE = 3001 };

#define FRAME (KEPT_RATE / 50)              /* samples: 20 ms */
#define BITRATE 32000
#define PACKET_MAX 400                      /* bytes: four times what a frame takes at that rate */
#define FILE_MAX (KEPT_S * 50 * (2 + PACKET_MAX / 2) + 1024)        /* bytes: a longer one is not ours */
static const char magic[8] = "hmkept1";

/* Which sentence for which trouble of the voice.  Only what the Echo can tell for sure has one of its own; the last is for all else */
static const struct { enum trouble t; enum own say; const char *name; } kept[] = {
    { T_REACH, OWN_ALONE_REACH, "reach" }, { T_CREDIT, OWN_ALONE_CREDIT, "credit" }, { T_KEY, OWN_ALONE_KEY, "key" }, { T_NONE, OWN_ALONE_OTHER, "other" },
};
#define KEPT (sizeof kept / sizeof *kept)
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;       /* a leaf */
static uint8_t made[KEPT][16]; static int known;               /* what each file was made by, zeros: there is none; they were looked at */

static void path_of(size_t i, char p[300]) { char name[40]; snprintf(name, sizeof name, "direct-kept-%s", kept[i].name); state_path(p, 300, name); }
static void by_of(const uint8_t by[16], const char *text, uint8_t out[16])
{
    crypto_blake2b_ctx c; crypto_blake2b_init(&c, 16); crypto_blake2b_update(&c, by, 16); crypto_blake2b_update(&c, (const uint8_t *)text, strlen(text)); crypto_blake2b_final(&c, out);
}
/* The file of sentence I, whole: its bytes, 0 none that could be ours.  *OUT to be freed */
static size_t file_of(size_t i, uint8_t **out)
{
    char p[300]; FILE *f; size_t n = 0; path_of(i, p);
    if ((*out = malloc(FILE_MAX + 1)) && (f = fopen(p, "rb"))) { n = fread(*out, 1, FILE_MAX + 1, f); fclose(f); }
    return n > FILE_MAX || n < sizeof magic + 16 + 2 || memcmp(*out, magic, sizeof magic) ? 0 : n;
}
static void look(void)                      /* lock held */
{
    if (known) return;
    for (size_t i = 0; i < KEPT; i++) { uint8_t *d; if (file_of(i, &d)) memcpy(made[i], d + sizeof magic, 16); free(d); }
    known = 1;
}

int kept_wants(const uint8_t by[16])
{
    int n = 0;
    for (size_t i = 0; i < KEPT; i++) {
        char text[OWN_MAX]; uint8_t now[16]; by_of(by, own_say(text, sizeof text, kept[i].say, NULL, NULL), now);
        pthread_mutex_lock(&lock); look(); n += memcmp(made[i], now, 16) != 0; pthread_mutex_unlock(&lock);
    }
    return n;
}

static void le16(struct buf *b, size_t v) { const uint8_t two[2] = { (uint8_t)(v & 255), (uint8_t)(v >> 8) }; put(b, two, 2); }
/* PCM, N samples, as it is kept behind what it was made BY and its TEXT: 0, or -1 */
static int pack(struct buf *out, const uint8_t by[16], const char *text, const int16_t *pcm, size_t n)
{
    int e = 0; OpusEncoder *enc = opus_encoder_create(KEPT_RATE, 1, OPUS_APPLICATION_VOIP, &e); int16_t last[FRAME]; uint8_t packet[PACKET_MAX];
    if (!enc) return -1;
    opus_encoder_ctl(enc, OPUS_SET_BITRATE, BITRATE); opus_encoder_ctl(enc, OPUS_SET_SIGNAL, OPUS_SIGNAL_VOICE);
    put(out, magic, sizeof magic); put(out, by, 16); le16(out, strlen(text)); puts_(out, text);
    for (size_t at = 0; at < n + FRAME && !e; at += FRAME) {        /* (a frame of silence behind it: the coder is some milliseconds late) */
        const int16_t *frame = pcm + at;
        if (at + FRAME > n) { memset(last, 0, sizeof last); if (at < n) memcpy(last, pcm + at, (n - at) * 2); frame = last; }
        int32_t k = opus_encode(enc, frame, FRAME, packet, sizeof packet);
        if (k < 1) e = 1; else { le16(out, (size_t)k); put(out, packet, (size_t)k); }
    }
    opus_encoder_destroy(enc);
    return e || out->bad ? -1 : 0;
}
int kept_make(const uint8_t by[16], int (*voice)(const char *text, struct buf *pcm))
{
    for (size_t i = 0; i < KEPT; i++) {
        char text[OWN_MAX], p[300]; uint8_t now[16]; struct buf pcm = { 0 }, file = { 0 }; by_of(by, own_say(text, sizeof text, kept[i].say, NULL, NULL), now);
        pthread_mutex_lock(&lock); look(); int is = !memcmp(made[i], now, 16); pthread_mutex_unlock(&lock);
        if (is) continue;
        int rc = voice(text, &pcm) || pcm.bad || pcm.n < KEPT_RATE / 5 || pcm.n > (size_t)KEPT_S * KEPT_RATE * 2 ? -1 : pack(&file, now, text, (const int16_t *)(const void *)pcm.p, pcm.n / 2);
        if (!rc && (file.n > FILE_MAX || (path_of(i, p), statefile_write(p, 0644, file.p, file.n)))) { rc = -1; fprintf(stderr, "direct: what is said without a voice could not be kept (%s)\n", kept[i].name); }
        if (!rc) {
            fprintf(stderr, "direct: kept for when no voice can say it: \"%s\", %zu ms in %zu bytes\n", kept[i].name, pcm.n / (KEPT_RATE * 2 / 1000), file.n);
            pthread_mutex_lock(&lock); memcpy(made[i], now, 16); pthread_mutex_unlock(&lock);
        }
        buf_free(&pcm); buf_free(&file);
        if (rc) return -1;
    }
    return 0;
}

/* The file of sentence I to its sound and its words: 0, or -1 */
static int unpack(size_t i, struct buf *pcm, char *words, size_t cap)
{
    uint8_t *d; size_t n = file_of(i, &d), at = sizeof magic + 16, len = n ? d[at] | (size_t)d[at + 1] << 8 : 0; int e = 0, bad = !n || at + 2 + len > n || len >= cap;
    OpusDecoder *dec = bad ? NULL : opus_decoder_create(KEPT_RATE, 1, &e); int16_t frame[FRAME];
    if (dec) { memcpy(words, d + at + 2, len); words[len] = 0; at += 2 + len; }
    while (dec && !bad && at < n) {
        len = at + 2 <= n ? d[at] | (size_t)d[at + 1] << 8 : 0; at += 2;
        bad = !len || len > PACKET_MAX || at + len > n || opus_decode(dec, d + at, (int32_t)len, frame, FRAME, 0) != FRAME;
        if (!bad) put(pcm, frame, sizeof frame);
        at += len;
    }
    if (dec) opus_decoder_destroy(dec);
    free(d);
    if (!dec || bad || pcm->bad || !pcm->n) { buf_free(pcm); *pcm = (struct buf){ 0 }; return -1; }
    return 0;
}
int kept_get(enum trouble t, struct buf *pcm, char *words, size_t cap)
{
    size_t i = 0; while (i < KEPT - 1 && kept[i].t != t) i++;
    return !unpack(i, pcm, words, cap) || (i < KEPT - 1 && !unpack(KEPT - 1, pcm, words, cap)) ? 0 : -1;
}
