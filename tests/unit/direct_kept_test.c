/* What the Echo says when no voice can (src/hassmic/direct_kept.c), under ASan: the sentences are made once for a voice and anew for another, the sound that comes
 * back is the one that went in, a voice that fails or a disk that takes nothing leaves what was there, and a file that is cut or garbled is no sound and no crash. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../../src/hassmic/direct_kept.h"
#include "../../src/hassmic/direct_own.h"

/* in the place of direct_fault.c */
__thread char fault_said[240];

static int calls, fails; static double seconds = 2; static char asked[4][OWN_MAX];
/* A stand-in voice: a tone whose pitch goes by the sentence's length, so each has its own */
static double pitch_of(const char *text) { return 200 + 3.0 * (double)strlen(text); }
static int voice(const char *text, struct buf *pcm)
{
    snprintf(asked[calls++ % 4], OWN_MAX, "%s", text);
    if (fails) return -1;
    for (size_t i = 0; i < (size_t)(seconds * KEPT_RATE); i++) { int16_t v = (int16_t)(8000 * sin(2 * M_PI * pitch_of(text) * (double)i / KEPT_RATE)); put(pcm, &v, 2); }
    return 0;
}
/* the pitch of the tone of SECONDS in PCM, by where it crosses zero; *RMS: how loud it is */
static double pitch(const struct buf *pcm, double *rms)
{
    const int16_t *s = (const int16_t *)(const void *)pcm->p; size_t n = pcm->n / 2, crossed = 0; double sum = 0;
    for (size_t i = 1; i < n; i++) { crossed += (s[i] >= 0) != (s[i - 1] >= 0) && abs(s[i] - s[i - 1]) > 200; sum += (double)s[i] * s[i]; }
    *rms = sqrt(sum / (seconds * KEPT_RATE));
    return (double)crossed / 2 / seconds;
}
static char dir[200];
static long size_of(const char *name) { char p[300]; snprintf(p, sizeof p, "%s/direct-kept-%s", dir, name); FILE *f = fopen(p, "rb"); if (!f) return -1; fseek(f, 0, SEEK_END); long n = ftell(f); fclose(f); return n; }
static void is(enum trouble t, enum own what)
{
    struct buf pcm = { 0 }; char words[OWN_MAX], want[OWN_MAX]; double rms; own_say(want, sizeof want, what, NULL, NULL);
    assert(!kept_get(t, &pcm, words, sizeof words) && !strcmp(words, want));
    const double hz = pitch(&pcm, &rms), s = (double)pcm.n / 2 / KEPT_RATE;
    if (fabs(hz - pitch_of(want)) > 0.03 * pitch_of(want) || rms < 4000 || rms > 7500 || s < 2 || s > 2.05) { fprintf(stderr, "\"%s\": %.0f Hz for %.0f, rms %.0f, %.2f s\n", want, hz, pitch_of(want), rms, s); abort(); }
    buf_free(&pcm);
}

int main(void)
{
    static const char *const names[] = { "reach", "credit", "key", "other" }; const uint8_t ours[16] = "a voice", other[16] = "another voice"; struct buf pcm = { 0 }; char words[OWN_MAX];
    const char *tmp = getenv("TMPDIR"); snprintf(dir, sizeof dir, "%s/kept-XXXXXX", tmp ? tmp : "/tmp"); assert(mkdtemp(dir)); setenv("HASSMIC_STATE", dir, 1);

    /* an Echo that never had a voice has nothing to say, and a voice that fails makes nothing */
    assert(kept_get(T_CREDIT, &pcm, words, sizeof words) == -1 && !pcm.p && kept_wants(ours) == 4);
    fails = 1; assert(kept_make(ours, voice) == -1 && calls == 1 && kept_wants(ours) == 4 && size_of("reach") == -1); fails = 0; calls = 0;

    /* each once, and never again for the same voice and words */
    assert(!kept_make(ours, voice) && calls == 4 && !kept_wants(ours) && !kept_make(ours, voice) && calls == 4);
    is(T_REACH, OWN_ALONE_REACH); is(T_CREDIT, OWN_ALONE_CREDIT); is(T_KEY, OWN_ALONE_KEY);
    is(T_SLOW, OWN_ALONE_OTHER); is(T_DOWN, OWN_ALONE_OTHER); is(T_MODEL, OWN_ALONE_OTHER); is(T_ODD, OWN_ALONE_OTHER);       /* what nobody can tell for sure: the general one */
    long all = 0; for (int i = 0; i < 4; i++) { long n = size_of(names[i]); assert(n > 2000 && n < 2 * 6000); all += n; }      /* 2 s each */
    printf("direct_kept: four sentences of 2 s in %ld bytes\n", all);

    /* another voice: all four are wanted anew.  While it fails, or says too much or nothing, the old ones are still said */
    assert(kept_wants(other) == 4);
    fails = 1; assert(kept_make(other, voice) == -1 && calls == 5); fails = 0; is(T_CREDIT, OWN_ALONE_CREDIT);
    seconds = KEPT_S + 1; assert(kept_make(other, voice) == -1); seconds = 0.05; assert(kept_make(other, voice) == -1); seconds = 2; is(T_REACH, OWN_ALONE_REACH); assert(kept_wants(other) == 4);
    calls = 0; assert(!kept_make(other, voice) && calls == 4 && !kept_wants(other) && kept_wants(ours) == 4); is(T_KEY, OWN_ALONE_KEY);

    /* the sentences in another language: anew, with those words */
    assert(own_want("es") > 0 && own_take("es", "{\"ALONE_CREDIT\":\"No me queda saldo. Mira la p\\u00e1gina de facturaci\\u00f3n.\"}") == 1 && kept_wants(other) == 1);
    calls = 0; assert(!kept_make(other, voice) && calls == 1 && strstr(asked[0], "No me queda saldo")); is(T_CREDIT, OWN_ALONE_CREDIT);
    own_want("en"); assert(!kept_get(T_CREDIT, &pcm, words, sizeof words) && strstr(words, "No me queda saldo") && kept_wants(other) == 1); buf_free(&pcm); pcm = (struct buf){ 0 };      /* (a kept one says what it was made of, until it is made anew) */

    /* a disk that takes nothing: what was there stays */
    setenv("HASSMIC_STATE", "/nowhere/at/all", 1); assert(kept_make(ours, voice) == -1); setenv("HASSMIC_STATE", dir, 1); is(T_REACH, OWN_ALONE_REACH);

    /* a file that is cut anywhere, or has other bytes anywhere: no sound of it, or the sound it still is; and where the one for a trouble is gone, the general one */
    char p[300]; snprintf(p, sizeof p, "%s/direct-kept-credit", dir); FILE *f = fopen(p, "rb"); assert(f); static uint8_t whole[20000], bent[20000]; const size_t n = fread(whole, 1, sizeof whole, f); fclose(f); assert(n > 2000 && n < sizeof whole);
    snprintf(p, sizeof p, "%s/direct-kept-other", dir); assert(!unlink(p));
    snprintf(p, sizeof p, "%s/direct-kept-credit", dir);
    for (size_t cut = 0; cut < n; cut += cut < 64 ? 1 : 97) {
        f = fopen(p, "wb"); assert(f && fwrite(whole, 1, cut, f) == cut); fclose(f);
        if (!kept_get(T_CREDIT, &pcm, words, sizeof words)) assert(cut > 200 && pcm.n && pcm.n < 2 * KEPT_RATE * 2); else assert(!pcm.p);       /* (cut between two of its pieces it is a shorter sound) */
        buf_free(&pcm); pcm = (struct buf){ 0 };
    }
    for (size_t at = 0; at < n; at += at < 64 ? 1 : 53) {
        memcpy(bent, whole, n); bent[at] ^= 0xff; f = fopen(p, "wb"); assert(f && fwrite(bent, 1, n, f) == n); fclose(f);
        if (!kept_get(T_CREDIT, &pcm, words, sizeof words)) assert(pcm.n && strlen(words) < sizeof words); else assert(!pcm.p);
        buf_free(&pcm); pcm = (struct buf){ 0 };
    }
    memset(bent, 0xff, sizeof bent); memcpy(bent, whole, 26); f = fopen(p, "wb"); assert(f && fwrite(bent, 1, sizeof bent, f) == sizeof bent); fclose(f);       /* (words longer than the file) */
    assert(kept_get(T_CREDIT, &pcm, words, sizeof words) == -1);
    static uint8_t endless[200000]; const size_t from = 26 + (size_t)(whole[24] | whole[25] << 8); memcpy(endless, whole, from);                       /* (its words, then half an hour of pieces of one byte) */
    for (size_t at = from; at + 3 <= sizeof endless; at += 3) memcpy(endless + at, (const uint8_t[3]){ 1, 0, 0x08 }, 3);
    f = fopen(p, "wb"); assert(f && fwrite(endless, 1, from + (sizeof endless - from) / 3 * 3, f)); fclose(f); assert(kept_get(T_CREDIT, &pcm, words, sizeof words) == -1 && !pcm.p);
    unlink(p); snprintf(p, sizeof p, "%s/direct-kept-other", dir); f = fopen(p, "wb"); assert(f && fwrite(whole, 1, n, f) == n); fclose(f);
    assert(!kept_get(T_CREDIT, &pcm, words, sizeof words) && pcm.n); buf_free(&pcm);

    for (int i = 0; i < 4; i++) { snprintf(p, sizeof p, "%s/direct-kept-%s", dir, names[i]); unlink(p); }
    snprintf(p, sizeof p, "%s/direct-own.json", dir); unlink(p); rmdir(dir);
    printf("direct_kept: ok\n");
    return 0;
}
