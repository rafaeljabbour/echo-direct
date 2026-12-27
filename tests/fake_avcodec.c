/* A stand-in for the firmware's FFmpeg 4, so far as a2dp_codecs.c uses it, for tests/fake_direct_radio.py: each AAC frame "decodes" to 1024
 * samples of a tone, at the rate and for the channels its ADTS header says.  Whether the real one plays is known from the Echos. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct packet { void *buf; int64_t pts, dts; uint8_t *data; int size; };
struct frame { uint8_t *data[8]; int linesize[8]; uint8_t **ext; int width, height, samples, format; int channels, rate; int16_t pcm[2048]; };
struct context { int frames, channels, rate; double at; };

unsigned avcodec_version(void) { return 58u << 16; }
void *avcodec_find_decoder_by_name(const char *name) { return !strcmp(name, "aac") || !strcmp(name, "aac_latm") ? "aac" : NULL; }
void *avcodec_alloc_context3(const void *codec) { (void)codec; return calloc(1, sizeof(struct context)); }
int avcodec_open2(void *c, const void *codec, void **o) { (void)c; (void)codec; (void)o; return 0; }
void avcodec_free_context(void **c) { free(*c); *c = NULL; }
void *av_packet_alloc(void) { return calloc(1, sizeof(struct packet)); }
int av_new_packet(void *p, int n) { struct packet *k = p; k->data = calloc(1, (size_t)n + 64); k->size = n; return k->data ? 0 : -1; }
void av_packet_unref(void *p) { struct packet *k = p; free(k->data); k->data = NULL; k->size = 0; }
void av_packet_free(void **p) { av_packet_unref(*p); free(*p); *p = NULL; }
void *av_frame_alloc(void) { return calloc(1, sizeof(struct frame)); }
void av_frame_unref(void *f) { (void)f; }
void av_frame_free(void **f) { free(*f); *f = NULL; }
int av_frame_get_channels(const void *f) { return ((const struct frame *)f)->channels; }
int av_frame_get_sample_rate(const void *f) { return ((const struct frame *)f)->rate; }
void av_log_set_level(int l) { (void)l; }
int avcodec_send_packet(void *c, const void *p)
{
    static const int hz[] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350 };
    struct context *x = c; const struct packet *k = p; const uint8_t *d = k->data;
    if (k->size < 7 || d[0] != 0xff || (d[1] & 0xf6) != 0xf0 || (d[2] >> 2 & 15) > 12) return -1;
    x->rate = hz[d[2] >> 2 & 15]; x->channels = (d[2] & 1) << 2 | d[3] >> 6; x->frames = 1;
    return x->channels == 1 || x->channels == 2 ? 0 : -1;
}
int avcodec_receive_frame(void *c, void *f)
{
    struct context *x = c; struct frame *o = f;
    if (!x->frames) return -11;
    x->frames = 0; o->samples = 1024; o->format = 1; o->channels = x->channels; o->rate = x->rate; o->data[0] = (uint8_t *)o->pcm; o->ext = o->data;
    for (int i = 0; i < 1024; i++, x->at += 6.283185307 * 440 / x->rate) for (int k = 0; k < x->channels; k++) o->pcm[i * x->channels + k] = (int16_t)(8000 * sin(x->at));
    return 0;
}
