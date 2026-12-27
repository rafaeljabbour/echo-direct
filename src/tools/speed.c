/* Speech at another speed, by hand (src/hassmic/direct_stretch.c): to hear it, and to see what it costs on an Echo.
 *   speed <percent> <in.wav> <out.wav>     16 bit, one channel or two, 8 to 48 kHz
 *   speed                                  a minute of a voice-like sound at each speed: how much of one core it takes while it plays
 * No library but C's: make build/<device>/speed, adb push it to /data/local/tmp, run it there */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../hassmic/direct_stretch.h"

static struct stretch s;
static double cpu(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

struct wav { FILE *f; int ch; size_t frames; };
static int to_file(void *arg, const int16_t *pcm, size_t n) { struct wav *w = arg; w->frames += n; return fwrite(pcm, 2 * (size_t)w->ch, n, w->f) != n; }
static void head(FILE *f, int rate, int ch, size_t frames)
{
    const uint32_t data = (uint32_t)(frames * 2 * (size_t)ch), riff = data + 36, fmt = 16, hz = (uint32_t)rate, bytes = hz * 2 * (uint32_t)ch; const uint16_t pcm = 1, c = (uint16_t)ch, block = (uint16_t)(2 * ch), bits = 16;
    rewind(f); fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&c, 2, 1, f);
    fwrite(&hz, 4, 1, f); fwrite(&bytes, 4, 1, f); fwrite(&block, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
}
static int file(int percent, const char *from, const char *to)
{
    char id[4]; uint8_t fmt[16] = { 0 }; uint32_t n; int16_t pcm[960 * 2]; FILE *f = fopen(from, "rb");
    if (!f || fseek(f, 12, SEEK_SET)) { perror(from); return 1; }
    while (fread(id, 1, 4, f) == 4 && fread(&n, 4, 1, f) == 1 && memcmp(id, "data", 4)) {
        const uint32_t k = !memcmp(id, "fmt ", 4) && n >= 16 ? 16 : 0;
        if (k && fread(fmt, 1, 16, f) != 16) break;
        fseek(f, (long)(n - k + (n & 1)), SEEK_CUR);
    }
    const int ch = fmt[2], rate = fmt[4] | fmt[5] << 8 | fmt[6] << 16;
    if (fmt[0] != 1 || fmt[14] != 16 || ch < 1 || ch > 2 || rate < 8000 || rate > STRETCH_RATE) { fprintf(stderr, "%s: not a WAV file of that kind\n", from); return 1; }
    struct wav w = { fopen(to, "wb"), ch, 0 }; size_t in = 0, k;
    if (!w.f) { perror(to); return 1; }
    head(w.f, rate, ch, 0); stretch_begin(&s, rate, ch);
    while ((k = fread(pcm, 2 * (size_t)ch, 960, f))) { in += k; stretch_put(&s, pcm, k, percent, to_file, &w); }
    stretch_end(&s, to_file, &w); head(w.f, rate, ch, w.frames);
    printf("%.2f s became %.2f s\n", (double)in / rate, (double)w.frames / rate);
    return fclose(w.f) != 0;
}

static int heard(void *arg, const int16_t *pcm, size_t n) { (void)pcm; *(size_t *)arg += n; return 0; }
static void bench(const char *what, int rate, int ch)
{
    static const int at[] = { 50, 85, 115, 150, 200, 250 }; enum { SECS = 60, BLOCK = 1152 };
    const size_t n = (size_t)(SECS * rate); int16_t *pcm = malloc(n * (size_t)ch * 2); double phase = 0;
    if (!pcm) return;
    for (size_t i = 0; i < n; i++) {        /* pulses of 90 to 160 Hz with a little noise: every place is looked at whatever is in it */
        phase += (125 + 35 * sin((double)i / rate * 3)) / rate; if (phase >= 1) phase -= 1;
        for (int c = 0; c < ch; c++) pcm[i * (size_t)ch + (size_t)c] = (int16_t)(9000 * exp(-phase * 9) * sin(phase * 40) + rand() % 400);
    }
    for (size_t k = 0; k < sizeof at / sizeof *at; k++) {
        size_t out = 0, i = 0; stretch_begin(&s, rate, ch); const double t = cpu();
        for (; i + BLOCK <= n; i += BLOCK) stretch_put(&s, pcm + i * (size_t)ch, BLOCK, at[k], heard, &out);
        const double took = cpu() - t, plays = (double)out / rate;
        printf("%-34s %3d%%: %5.0f ms for %3.0f s heard, %.2f%% of a core\n", what, at[k], took * 1000, plays, took * 100 / plays);
    }
    free(pcm);
}
int main(int c, char **v)
{
    if (c == 4) return file(atoi(v[1]), v[2], v[3]);
    if (c != 1) { fprintf(stderr, "speed [<percent> <in.wav> <out.wav>]\n"); return 2; }
    bench("live conversation (16 kHz)", 16000, 1); bench("the voice (24 kHz)", 24000, 1); bench("podcast (44.1 kHz, two channels)", 44100, 2);
    return 0;
}
