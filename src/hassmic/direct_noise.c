/* Sounds to sleep by in direct mode: "play rain", "white noise for an hour".  A source of the player (direct_player.h) that has nothing to
 * fetch: every sample is made here, so there is no loop, no seam, no file and no internet.
 *
 * White, pink and brown noise by their spectrum: even, -3 and -6 dB an octave.  Rain: a broad hiss that swells a little, and over it
 * about ninety drops a second, each a short ringing of its own pitch, most of them faint.  The sea: three waves, each on its own time, that
 * rise dark, break bright and run out as a hiss, over a low rumble.
 * All five are as loud as each other to the ear (-26 LUFS), far under music, and come up over a few seconds.
 *
 * One of them at a time, on the player's thread alone: N needs no lock. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "direct_match.h"
#include "direct_noise.h"

#define RATE ((float)NOISE_RATE)
#define RISE (3 * NOISE_RATE)               /* samples until it is at its level */
#define DROPS 24                            /* that ring at once */
#define WAVES 3
#define TWO_PI 6.2831853f

static struct {
    uint32_t seed; long long n;             /* n: samples made since it began */
    float pink[3], brown, low[2], high, rumble, gust, gust_to;
    struct drop { float a, b, y1, y2; int left; } drop[DROPS]; int drops;
    struct wave { float at, step, size, loud, loud_to, bright, bright_to, l1, l2; } wave[WAVES];
} N;

static float white(void)                    /* -1 to 1, xorshift32 */
{
    N.seed ^= N.seed << 13; N.seed ^= N.seed >> 17; N.seed ^= N.seed << 5;
    return (float)(int32_t)N.seed * (1.0f / 2147483648.0f);
}
static float chance(void) { return (white() + 1) * 0.5f; }
static float coef(float hz) { return 1 - expf(-TWO_PI * hz / RATE); }           /* of a one-pole filter */
/* a high pass, in place of what the speaker cannot play and only costs it room to move */
static float above(float x, float *low, float k) { *low += (x - *low) * k; return x - *low; }

static float pink(float w)                  /* three one-pole filters, within 0.5 dB of -3 dB an octave from 40 Hz on (Paul Kellet's) */
{
    N.pink[0] = 0.99765f * N.pink[0] + w * 0.0990460f; N.pink[1] = 0.96300f * N.pink[1] + w * 0.2965164f; N.pink[2] = 0.57000f * N.pink[2] + w * 1.0526913f;
    return N.pink[0] + N.pink[1] + N.pink[2] + w * 0.1848f;
}
static float brown(float w) { return N.brown += (w - N.brown) * 0.0035f; }      /* -6 dB an octave from 27 Hz on */

static float rain(int slow)                 /* SLOW: once in 4096 samples, for what changes slowly */
{
    const float w = white(); float y = 0;
    if (slow) N.gust_to = 1 + 0.35f * white();
    N.gust += (N.gust_to - N.gust) * 0.00001f;
    N.low[0] += (w - N.low[0]) * 0.23f; N.low[1] += (N.low[0] - N.low[1]) * 0.60f;        /* the hiss: under 700 Hz and from 2 kHz on it falls */
    y = (0.42f * above(N.low[1], &N.high, 0.088f) + 0.016f * pink(w)) * N.gust;
    if (chance() < 90 / RATE && N.drops < DROPS) {
        const float f = 700 * powf(7, chance()), ms = 0.9f + 2.6f * chance(), r = expf(-1000 / (ms * RATE)), size = 0.10f / powf(0.025f + chance(), 0.62f);
        N.drop[N.drops++] = (struct drop){ .a = 2 * r * cosf(TWO_PI * f / RATE), .b = -r * r, .y1 = size * sinf(TWO_PI * f / RATE) * N.gust, .left = (int)(ms * 6 * RATE / 1000) };
    }
    for (int i = 0; i < N.drops; i++) {
        struct drop *d = &N.drop[i]; const float v = d->a * d->y1 + d->b * d->y2;
        y += d->y1; d->y2 = d->y1; d->y1 = v;
        if (!--d->left) *d = N.drop[--N.drops], i--;
    }
    return y;
}
static float sea(int slow)
{
    float y = 1.9f * above(brown(white()), &N.rumble, 0.012f) + 0.022f * above(pink(white()), &N.high, 0.02f);
    for (int i = 0; i < WAVES; i++) {
        struct wave *w = &N.wave[i];
        if (slow) {                         /* where it is in its rise, its breaking and its run back down the beach */
            if ((w->at += w->step * 4096) >= 1) { w->at = 0; w->step = 1 / (RATE * (9 + 6 * chance())); w->size = 0.55f + 0.45f * chance(); }
            const float rise = w->at < 0.38f ? w->at / 0.38f : 1, fall = w->at < 0.38f ? 0 : (w->at - 0.38f) / 0.62f;
            w->loud_to = w->size * rise * sqrtf(rise) * expf(-2.0f * fall) * (1 - fall);
            w->bright_to = coef(260 + 1500 * rise * rise * rise * (1 - 0.4f * fall) * w->size);
        }
        w->loud += (w->loud_to - w->loud) * 0.0003f; w->bright += (w->bright_to - w->bright) * 0.0003f;
        w->l1 += (white() - w->l1) * w->bright; w->l2 += (w->l1 - w->l2) * w->bright;
        y += (0.75f * w->l2 + 0.25f * w->l1) * w->loud;
    }
    return y;
}

static const struct { const char *id, *name, *words[3]; } noises[NOISES] = {
    { "white", "white noise", { "white" } }, { "pink", "pink noise", { "pink" } }, { "brown", "brown noise", { "brown", "red noise" } },
    { "rain", "rain", { "rain" } }, { "sea", "sea", { "sea", "ocean", "wave" } } };

static void make(const struct tune *t, int first, int16_t *o, int n)
{
    int k = 0; while (k < NOISES - 1 && strcmp(noises[k].id, t->id)) k++;
    if (first) {
        memset(&N, 0, sizeof N); N.seed = 0x9e3779b9u ^ (uint32_t)limit_now(); if (!N.seed) N.seed = 1;
        N.gust = N.gust_to = 1;
        for (int i = 0; i < WAVES; i++) { N.wave[i].at = (float)i / WAVES; N.wave[i].step = 1 / (RATE * (10 + (float)i)); N.wave[i].size = 0.7f; }
    }
    for (int i = 0; i < n; i++, N.n++) {
        const int slow = !(N.n & 4095); float y;
        switch (k) {
        case 0: y = 0.060f * white(); break;
        case 1: y = 0.030f * above(pink(white()), &N.high, 0.004f); break;
        case 2: y = 4.4f * above(brown(white()), &N.high, 0.005f); break;
        case 3: y = 0.40f * rain(slow); break;
        default: y = 0.58f * sea(slow);
        }
        if (N.n < RISE) { const float g = (float)N.n / RISE; y *= g * g; }
        o[i] = (int16_t)lrintf(32767 * (y > 1 ? 1 : y < -1 ? -1 : y));
    }
}

const struct tune_source noise_source = { .live = 1, .make = make };

const char *noise_id(int i) { return noises[i].id; }
const char *noise_name(int i) { return noises[i].name; }
int noise_named(const char *words)
{
    const char *at;
    char w[100] = " "; fold(words, w + 1, sizeof w - 1);        /* (" rain": not a train) */
    for (int i = 0; i < NOISES; i++) for (int k = 0; k < 3 && noises[i].words[k]; k++) if ((at = strstr(w, noises[i].words[k])) && at[-1] == ' ') return i;
    return -1;
}
void noise_start(int i)
{
    struct tune t[NOISES]; memset(t, 0, sizeof t);
    for (int k = 0; k < NOISES; k++) { snprintf(t[k].id, sizeof t[k].id, "%s", noises[k].id); snprintf(t[k].name, sizeof t[k].name, "%s", noises[k].name); }
    player_start(&noise_source, t, NOISES, i);
}
