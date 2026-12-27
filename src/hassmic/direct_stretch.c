/* WSOLA (Verhelst and Hertlein, 1993): the sound is laid down anew in pieces of 15 ms, each taken from where the speed says and then a little to the side, where it
 * goes on most like what was heard last; one fades into the other.  So whole periods of the voice are left out or come twice, and none is bent: the pitch stays.
 * The next frame of the last piece (`next`) is kept, so that at any time what waits can simply be played on: that is the way back to 100, and the end */
#include "direct_stretch.h"
#include <math.h>
#include <string.h>

void stretch_begin(struct stretch *s, int rate, int ch)
{
    s->rate = rate; s->ch = ch; s->n = s->next = 0; s->want = 0;
    const int can = ch >= 1 && ch <= 2 && rate >= 8000 && rate <= STRETCH_RATE;
    s->hop = can ? STRETCH_HOP(rate) : 0; s->reach = rate / 100; s->step = rate / 8000 ? rate / 8000 : 1;       /* (10 ms to each side: a whole period of a voice of 50 Hz) */
    for (int i = 0; i < s->hop; i++) s->in[i] = (float)(0.5 - 0.5 * cos(M_PI * (i + 0.5) / s->hop));
}
/* How well what is at AT goes on from `next`, by every STEPth frame: the correlation, squared, for the loudness of what is there */
static float fits(const struct stretch *s, int at, int step)
{
    const int16_t *a = s->one + s->next, *b = s->one + at; int64_t both = 0, own = 1;
    for (int i = 0; i < s->hop; i += step) { both += a[i] * b[i]; own += b[i] * b[i]; }
    const float f = (float)both; return f < 0 ? -f * f / (float)own : f * f / (float)own;
}
static int best(const struct stretch *s, int from, int to, int at, int step, int every)
{
    float most = fits(s, at, every);        /* (in silence all are the same, and the place that was wanted stays) */
    for (int i = from; i <= to; i += step) { const float f = fits(s, i, every); if (f > most) { most = f; at = i; } }
    return at;
}
static int piece(struct stretch *s, int percent, stretch_out *out, void *arg)
{
    int16_t o[STRETCH_HOP(STRETCH_RATE) * 2]; const int ch = s->ch, want = (int)s->want, low = want > s->reach ? want - s->reach : 0;
    int at = best(s, low, want + s->reach, want, s->step, s->step);
    const int near = at - s->step + 1, far = at + s->step - 1, last = want + s->reach;
    at = best(s, near > 0 ? near : 0, far < last ? far : last, at, 1, s->step);
    const int16_t *a = s->pcm + s->next * ch, *b = s->pcm + at * ch;
    for (int i = 0; i < s->hop; i++) for (int c = 0; c < ch; c++, a++, b++) o[i * ch + c] = (int16_t)lrintf((float)*a + s->in[i] * (float)(*b - *a));
    s->next = at + s->hop; s->want += s->hop * percent / 100.0;
    int gone = (int)s->want - s->reach; if (gone > s->next) gone = s->next;
    if (gone > 0) {
        s->n -= gone; s->next -= gone; s->want -= gone;
        memmove(s->pcm, s->pcm + gone * ch, (size_t)(s->n * ch) * 2); memmove(s->one, s->one + gone, (size_t)s->n * 2);
    }
    return out(arg, o, (size_t)s->hop);
}
int stretch_end(struct stretch *s, stretch_out *out, void *arg)
{
    const int from = s->next, n = s->n - from; s->n = s->next = 0; s->want = 0;
    return n > 0 ? out(arg, s->pcm + from * s->ch, (size_t)n) : 0;
}
int stretch_put(struct stretch *s, const int16_t *pcm, size_t frames, int percent, stretch_out *out, void *arg)
{
    int rc = 0; percent = percent < STRETCH_MIN ? STRETCH_MIN : percent > STRETCH_MAX ? STRETCH_MAX : percent;
    if (percent == 100 || !s->hop) return (rc = stretch_end(s, out, arg)) || !frames ? rc : out(arg, pcm, frames);
    while (frames && !rc) {
        const int k = frames < (size_t)(STRETCH_ROOM - s->n) ? (int)frames : STRETCH_ROOM - s->n;
        memcpy(s->pcm + s->n * s->ch, pcm, (size_t)(k * s->ch) * 2);
        for (int i = 0; i < k; i++) s->one[s->n + i] = s->ch == 1 ? s->pcm[s->n + i] : (int16_t)((s->pcm[2 * (s->n + i)] + s->pcm[2 * (s->n + i) + 1]) / 2);
        s->n += k; pcm += k * s->ch; frames -= (size_t)k;
        while (!rc && (int)s->want + s->reach + s->hop <= s->n && s->next + s->hop <= s->n) rc = piece(s, percent, out, arg);
    }
    return rc;
}
