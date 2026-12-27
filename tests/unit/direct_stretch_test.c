/* Speech at another speed (src/hassmic/direct_stretch.c), under ASan: as long as it should be at every speed, rate and number of channels; its pitch; no click;
 * silence stays silence; pieces of one sample make the same sound as large ones; a change on the way and back to normal */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_stretch.h"

#define ROOM (48000 * 20)
static int16_t in[ROOM * 2], out[ROOM * 2], once[ROOM * 2]; static size_t got; static int ch, stop_after;
static int keep(void *arg, const int16_t *pcm, size_t n)
{
    assert(arg == out && (got + n) * (size_t)ch <= sizeof out / 2); memcpy(out + got * (size_t)ch, pcm, n * (size_t)ch * 2); got += n;
    return stop_after && !--stop_after ? 7 : 0;
}
static struct stretch s;
static void run(int rate, size_t frames, int percent, size_t piece)
{
    got = 0; stretch_begin(&s, rate, ch);
    for (size_t i = 0; i < frames; i += piece) assert(!stretch_put(&s, in + i * (size_t)ch, frames - i < piece ? frames - i : piece, percent, keep, out));
    assert(!stretch_end(&s, keep, out)); assert(!stretch_end(&s, keep, out));
}
/* a voice: pulses at HZ through a mouth, each word loud and then soft; the second channel is the first at half its loudness */
static void voice(int rate, size_t frames, double hz)
{
    double phase = 0;
    for (size_t i = 0; i < frames; i++) {
        phase += hz / rate; if (phase >= 1) phase -= 1;
        const double t = (double)i / rate, v = 9000 * exp(-phase * 6) * sin(2 * M_PI * phase * 5) * (0.55 + 0.45 * sin(2 * M_PI * 3 * t));
        in[i * (size_t)ch] = (int16_t)v; if (ch == 2) in[2 * i + 1] = (int16_t)(v / 2);
    }
}
static int bend(const int16_t *x, size_t n) { int most = 0; for (size_t i = 2; i < n; i++) { int d = abs(x[i * (size_t)ch] - 2 * x[(i - 1) * (size_t)ch] + x[(i - 2) * (size_t)ch]); if (d > most) most = d; } return most; }
static double pitch(const int16_t *x, size_t n, int rate)      /* by the delay at which it is most like itself, 60 to 400 Hz */
{
    double best = 0; int at = 1;
    for (int d = rate / 400; d <= rate / 60; d++) {
        double both = 0, a = 1, b = 1;
        for (size_t i = 0; i + (size_t)d < n; i++) { const double p = x[i * (size_t)ch], q = x[(i + (size_t)d) * (size_t)ch]; both += p * q; a += p * p; b += q * q; }
        both /= sqrt(a * b); if (both > best * 1.02) { best = both; at = d; }
    }
    return (double)rate / at;
}
int main(void)
{
    static const int rates[] = { 8000, 16000, 22050, 24000, 44100, 48000 }, speeds[] = { 50, 60, 70, 85, 99, 101, 115, 130, 150, 175, 200, 250 };
    for (size_t r = 0; r < sizeof rates / sizeof *rates; r++) for (ch = 1; ch <= 2; ch++) for (size_t v = 0; v < sizeof speeds / sizeof *speeds; v++) {
        const int rate = rates[r]; const size_t n = (size_t)rate * 4, want = n * 100 / (size_t)speeds[v];
        voice(rate, n, 120); run(rate, n, speeds[v], 1152);
        assert(labs((long)got - (long)want) <= rate / 20);              /* 50 ms, however long it is */
        assert(bend(out, got) <= bend(in, n) * 11 / 10);
        const double hz = pitch(out + (size_t)rate / 2 * (size_t)ch, (size_t)rate / 2, rate); assert(fabs(hz / 120 - 1) < 0.02);
        if (ch == 2) for (size_t i = 0; i < got; i++) assert(abs(out[2 * i + 1] - out[2 * i] / 2) <= 1);      /* both are moved alike */
    }
    puts("ok   every rate, one channel and two, 50 to 250 percent: the length, the pitch, no click");

    ch = 1;
    for (double hz = 60; hz < 380; hz *= 1.3) for (int v = 50; v <= 250; v += 50) { voice(24000, 48000, hz); run(24000, 48000, v, 4800); assert(fabs(pitch(out + 4800, 12000, 24000) / hz - 1) < 0.02); }
    puts("ok   from a deep voice to a child's");

    voice(24000, 48000, 200); run(24000, 48000, 130, 48000); const size_t n = got; memcpy(once, out, n * 2);
    for (size_t piece = 1; piece < 9000; piece = piece * 3 + 1) { run(24000, 48000, 130, piece); assert(got == n && !memcmp(once, out, n * 2)); }
    puts("ok   pieces of any size make the same sound");

    run(24000, 48000, 100, 777); assert(got == 48000 && !memcmp(in, out, got * 2));
    memset(in, 0, 96000); run(24000, 48000, 70, 480); for (size_t i = 0; i < got; i++) assert(!out[i]);
    for (size_t few = 0; few < 1500; few += 7) { voice(24000, few, 200); run(24000, few, 200, 100); assert(got <= few && (!few || got)); }      /* less than one piece of it: it is heard all the same */
    for (int i = 0; i < 48000; i++) in[i] = i / 50 % 2 ? 32767 : -32768;
    run(24000, 48000, 85, 1000); for (size_t i = 0; i < got; i++) assert(out[i] >= -32768);        /* (UBSan: nothing overflows) */
    static const int more[][2] = { { 96000, 2 }, { 88200, 1 }, { 48000, 6 }, { 4000, 1 }, { 0, 1 } };          /* what it cannot bend passes, and nothing is written out of place */
    for (size_t i = 0; i < sizeof more / sizeof *more; i++) { ch = more[i][1]; run(more[i][0], 48000, 150, 1024); assert(got == 48000 && !memcmp(in, out, got * (size_t)ch * 2)); }
    ch = 1;
    puts("ok   normal speed is the sound itself; silence, a word of a few samples, the loudest there is");

    voice(24000, 96000, 150); got = 0; stretch_begin(&s, 24000, 1); double due = 0;
    for (size_t i = 0; i < 96000; i += 480) { const int v = (int[]){ 100, 200, 100, 50, 130, 9999, 1 }[i / 480 / 30]; const int real = v > 250 ? 250 : v < 50 ? 50 : v; due += 48000.0 / real; assert(!stretch_put(&s, in + i, 480, v, keep, out)); }
    assert(!stretch_end(&s, keep, out)); assert(fabs((double)got - due) < 24000 * 0.05 * 7); assert(bend(out, got) <= bend(in, 96000) * 11 / 10);
    puts("ok   another speed on the way, back to normal, and none that there is not");
    stop_after = 3; assert(stretch_put(&s, in, 96000, 150, keep, out) == 7); stop_after = 1; assert(stretch_put(&s, in, 480, 100, keep, out) == 7); stop_after = 0;
    puts("ok   who has heard enough gets no more"); puts("PASS");
}
