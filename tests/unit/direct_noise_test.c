/* The sounds to sleep by (src/hassmic/direct_noise.c), under ASan: ten minutes of each.  Never cut off, as loud at the end as at the beginning, as loud as each
 * other to the ear, never the same twice; the noises by their spectrum. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_buf.h"
#include "direct_noise.h"

static struct tune list[TUNES_MAX]; static int count, began;
void player_start(const struct tune_source *of, const struct tune *t, int n, int at) { assert(of == &noise_source && of->live); memcpy(list, t, sizeof *t * (size_t)n); count = n; began = at; }
void put(struct buf *b, const void *d, size_t n) { (void)b; (void)d; (void)n; }
void putf(struct buf *b, const char *f, ...) { (void)b; (void)f; }

/* the level of a band an octave wide around HZ, in dB: a band pass of two poles, run over it */
static double band(const int16_t *x, int n, double hz)
{
    double w = 2 * M_PI * hz / NOISE_RATE, al = sin(w) * sinh(log(2) / 2 * w / sin(w)), a0 = 1 + al, x1 = 0, x2 = 0, y1 = 0, y2 = 0, e = 0;
    for (int i = 0; i < n; i++) { double y = (al * x[i] - al * x2 + 2 * cos(w) * y1 - (1 - al) * y2) / a0; x2 = x1; x1 = x[i]; y2 = y1; y1 = y; e += y * y; }
    return 10 * log10(e / n);
}
int main(void)
{
    enum { MINUTE = 60 * NOISE_RATE, PART = 2048 }; int16_t *o = malloc(sizeof *o * (MINUTE + PART)), *was = malloc(sizeof *was * MINUTE);
    static const double slope[NOISES] = { 3, 0, -3 };               /* dB an octave more, in bands an octave wide */
    for (int k = 0; k < NOISES; k++) {
        double first = 0, low = 1e9, high = -1e9;
        noise_start(k); assert(count == NOISES && began == k && !strcmp(list[k].id, noise_id(k)) && noise_named(noise_name(k)) == k);
        for (int m = 0; m < 10; m++) {
            for (int i = 0; i < MINUTE; i += PART) noise_source.make(&list[k], !m && !i, o + i, PART);
            assert(m || (abs(o[0]) < 2 && abs(o[NOISE_RATE / 10]) < 300));      /* (it comes up from nothing) */
            assert(!m || memcmp(o, was, sizeof *o * MINUTE)); memcpy(was, o, sizeof *o * MINUTE);
            double e = 0; int peak = 0; for (int i = m ? 0 : 4 * NOISE_RATE; i < MINUTE; i++) { e += (double)o[i] * o[i]; if (abs(o[i]) > peak) peak = abs(o[i]); }
            e = 10 * log10(e / (m ? MINUTE : MINUTE - 4 * NOISE_RATE)) - 90.3; if (!m) first = e; if (e < low) low = e; if (e > high) high = e;
            assert(peak < 32767 && peak > 1000);
        }
        assert(fabs(first - (low + high) / 2) < 1.5 && high - low < 3);        /* (the sea's waves are by chance: 1.3 between its minutes as a rule, 2 in three runs of a hundred) */
        if (k < 3) { double a = band(o, MINUTE, 500), b = band(o, MINUTE, 4000); assert(fabs((b - a) / 3 - slope[k]) < 0.5); }
        printf("%-12s %.1f dBFS, within %.1f dB over ten minutes\n", noise_name(k), first, high - low);
    }
    assert(noise_named("Some RAIN, please") == 3 && noise_named("ocean waves") == 4 && noise_named("the train") == -1 && noise_named("") == -1 && noise_named("whales") == -1);
    free(o); free(was); puts("PASS");
}
