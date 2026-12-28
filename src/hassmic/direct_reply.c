#include "direct_reply.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core.h"
#include "direct_ask.h"
#include "direct_conf.h"
#include "direct_health.h"
#include "direct_kept.h"
#include "direct_limit.h"
#include "direct_run.h"
#include "direct_speed.h"
#include "direct_spoken.h"
#include "direct_stretch.h"
#include "direct_usage.h"
#include "http.h"
#include "logread.h"
#include "screen.h"
#include "speech.h"

#define ALOUD_S 600                         /* of one answer.  An AI may write for an hour, and a voice in an empty room costs money: a story for the evening is shorter */

static struct stretch bent;                  /* the worker's: the piece that is being said */
static int to_speaker(void *arg, const int16_t *pcm, size_t frames)
{
    struct speech *s = arg; atomic_fetch_add(&s->sent, frames * 2); core_tts_data(pcm, frames * 2);
    return 0;
}
/* Where the wait for the first sound went, by this thread's question: for the month's numbers (direct_usage.h).  Without an AI the Echo says why there is no answer,
 * and only the voice's part is one */
static void parts_took(const struct speech *s, long long now)
{
    char name[80]; const long all = (long)(run_pace.heard - run_pace.last), words = hear_took.ms < all ? hear_took.ms : all;
    if (speaker) {
        usage_took(USAGE_PAUSE, "", all - words); usage_took(USAGE_WORDS, hear_took.by, words);
        usage_took(USAGE_ANSWER, conf_str(speaker, "title", "that AI", name, sizeof name), (long)(run_pace.thought - run_pace.heard));
    }
    usage_took(USAGE_VOICE, s->by, (long)(now - run_pace.thought));
}

static void *listening(void *arg);
static int held(struct telling *w);
static void tell_screen(struct telling *w, const char *written, int all);
static int speech_data(void *arg, const void *d, size_t n)
{
    struct speech *s = arg; const char *p = d;
    if (s->held) {                          /* the beginning of what may yet be an aside before a tool: its sound is there, and waits until that is known */
        struct telling *w = s->held; const long long came = limit_now();
        if (!held(w)) return 1;
        s->held = NULL; run_pace.thought += limit_now() - came;       /* (the AI's part of the wait, not the voice's) */
        w->hears = !pthread_create(&w->ear, NULL, listening, s);
        if (w->screen) tell_screen(w, w->ahead, 0);
    }
    if (!s->began) {
        if (!run_sure()) return 1;          /* (of an answer begun at a pause the first sound is ready, and the talker went on) */
        pthread_mutex_lock(&core_lock);
        if (s->gen == run_gen) { core_tts_begin(SPEECH_RATE, 1, 0); s->began = 1; if (s->show) screen_words(SCREEN_WORDS_REPLY, s->show); }
        pthread_mutex_unlock(&core_lock);
        free(s->show); s->show = NULL;
        atomic_store(&s->at, limit_now());
        if (run_pace.end) LOGT(LOG_REQUESTS, "direct: the first sound %lld ms after the request: its words %lld, the answer %lld, the voice %lld\n",
                           limit_now() - run_pace.end, run_pace.heard - run_pace.end, run_pace.thought - run_pace.heard, limit_now() - run_pace.thought);
        if (run_pace.end && s->began) { run_pace.first = (long)(limit_now() - run_pace.last); parts_took(s, limit_now()); }
        run_pace.end = 0;
        if (!s->began) return 1;
    }
    if (core_tts_flushing()) return 1;      /* the wake word or the button cut it */
    if (s->more) LOGT(LOG_REQUESTS, "direct: the next piece of it comes with %zu ms still to play\n", core_tts_queued() / (SPEECH_RATE * 2 / 1000));
    s->more = 0;
    if (s->odd && n) { char w[2] = { s->half, *p++ }; n--; s->odd = 0; int16_t one; memcpy(&one, w, 2); stretch_put(&bent, &one, 1, s->speed, to_speaker, s); }     /* a sample over two pieces */
    if (n & 1) { s->half = p[n - 1]; s->odd = 1; n--; }
    if (n) stretch_put(&bent, (const int16_t *)(const void *)p, n / 2, s->speed, to_speaker, s);
    /* half a minute ahead at most: the server waits meanwhile */
    while (core_tts_queued() > 30 * SPEECH_RATE * 2 && !stop_is(&stop_run) && !core_tts_flushing()) nanosleep(&(struct timespec){ 0, 50000000 }, NULL);
    return 0;
}

/* Beside the worker, which waits for a service or the speaker: how far the speaker is, and an end from outside ends the request as well.  Until all of
 * it is played.  (The end is only pushed after that: with it the mark of the cut is gone) */
static void *listening(void *arg)
{
    struct speech *s = arg; int took = 0;
    for (int on = 1; on; ) {
        int all = atomic_load(&s->all); size_t sent = atomic_load(&s->sent), left = core_tts_queued();
        if (!took && sent > left) { took = 1; usage_took(USAGE_SPEAKER, "", (long)(limit_now() - atomic_load(&s->at))); }
        pthread_mutex_lock(&core_lock);
        s->cut = s->gen != run_gen || (atomic_load(&s->sent) && core_tts_flushing());
        if (s->cut && s->gen == run_gen) stop_set(&stop_run, 1);
        if (!s->cut && sent > left && sent - left > s->heard) s->heard = sent - left;
        long at = s->screen && s->heard && !s->cut ? s->text + ((long)s->heard - s->sound) / s->rate : 0;
        pthread_mutex_unlock(&core_lock);
        if (at > 0) screen_words_at((size_t)at);
        on = !s->cut && !(all && !left);
        if (on) nanosleep(&(struct timespec){ 0, 20000000 }, NULL);
    }
    return NULL;
}

/* TEXT ends in a question, in any script (the Greek mark is a semicolon), whatever quote or bracket closes after it */
int reply_asks(const char *text)
{
    static const char *const mark[] = { "?", "\uff1f", "\u061f", ";", "\u037e" };
    static const char *const after[] = { " ", "\n", "\r", "\t", "\"", "'", ")", "]", "*", "_", "!", "\u00a0", "\u00bb", "\u200f", "\u2019", "\u201c", "\u201d", "\u203a", "\u3000", "\u300d", "\u300f", "\uff01", "\uff09" };
    size_t n = strlen(text);
#define ENDS(w) (n >= strlen(w) && !memcmp(text + n - strlen(w), w, strlen(w)))
    for (size_t i = 0; i < sizeof after / sizeof *after; i++) if (ENDS(after[i])) { n -= strlen(after[i]); i = (size_t)-1; }
    for (size_t i = 0; i < sizeof mark / sizeof *mark; i++) if (ENDS(mark[i])) return 1;
#undef ENDS
    return 0;
}

/* One piece of TEXT with O's service: its bytes in *N.  One that takes less at once than its kind does says so, and is asked again with half of it */
static struct { char base[256]; size_t most; } takes_less;      /* the worker's: the service that said so last, and how many bytes it takes.  (Another one gets its texts whole) */
static enum trouble say_piece(int o, const char *text, struct speech *s, size_t *n)
{
    size_t most = speech_of(o)->most; enum trouble t; const size_t before = atomic_load(&s->sent); char base[256]; service_url(&conf, o, base, sizeof base);
    if (!strcmp(base, takes_less.base) && takes_less.most < most) most = takes_less.most;
    for (;;) {
        *n = spoken_piece(text, most); s->odd = 0; speech_name(o, s->by); stretch_begin(&bent, SPEECH_RATE, 1);
        char *piece = strndup(text, *n); if (!piece) { snprintf(fault_said, sizeof fault_said, "no memory"); return T_DOWN; }
        t = ask_voice(o, piece, speech_data, s); free(piece);
        if (t != T_REFUSED || atomic_load(&s->sent) > before || *n < 200 || !(fault_wants(fault_said) & WANTS_SHORTER)) break;
        snprintf(takes_less.base, sizeof takes_less.base, "%s", base); takes_less.most = most = *n / 2;
        fprintf(stderr, "direct: text to speech: too long, once more with %zu bytes\n", most);
    }
    if (t != T_CUT) { stretch_end(&bent, to_speaker, s); health_went(SAY, o, t); }
    return t;
}

/* Where in the text and in its sound a piece ended */
struct mark { size_t text, sound; };
/* What the user has heard of TEXT after HEARD bytes of its sound: its bytes.  N MARKS.  How long the piece that is not all there yet will be, the ones before it tell */
static size_t heard_of(const char *text, const struct mark *mark, size_t n, size_t heard, double pace)
{
    struct mark was = { 0, 0 };
    for (size_t i = 0; i < n; was = mark[i++]) {
        if (heard >= mark[i].sound) continue;
        return spoken_words(text, was.text + (size_t)((double)(mark[i].text - was.text) * (double)(heard - was.sound) / (double)(mark[i].sound - was.sound)));
    }
    return spoken_words(text, was.text + (size_t)((double)(heard - was.sound) * pace));
}

static double pace_text = 15.0 / (SPEECH_RATE * 2);      /* bytes of text for a byte of sound, as it was last, at the speed PACE_SPEED.  The worker's */
static int pace_speed = 100;
#define FIRST_LEAST 60                      /* bytes, four seconds of English: the least that is said of an answer that is not all there.  What plays has to bridge the wait for the next piece */
#define ASIDE_LEAST 200                     /* the same while a tool may still be used.  What an AI says before it uses one is a sentence or two ("Let me look at your
                                             * calendar"), and that is not the answer; what goes on for longer is */
#define SOON_S 10                           /* so much is left to play: what is written until then can wait, in a larger piece */
#define AHEAD_MS 2000                       /* of sound: the least whose voice is asked for while nobody knows yet whether it is the answer.  It has to play until the
                                             * rest's voice begins, which took 0.6 s on a real Echo, 0.9 s one time in ten (146 requests, 2026-12-27) */
static size_t bytes_of(int ms) { return (size_t)(pace_text * speed_now() / pace_speed * (SPEECH_RATE * 2 / 1000) * ms); }
/* What W's AI does after the words whose sound is there (speech_data): 1 it goes on with the answer, or ended with it; 0 they were no answer, or nobody waits any more */
static int held(struct telling *w)
{
    struct buf text = { 0 }, plain = { 0 }; int k = 0;
    while (!k && !stop_is(&stop_run)) {
        k = w->writes(w->writer, &text);
        if (!k && text.p && !text.bad && spoken_so_far(&plain, text.p) >= ASIDE_LEAST) k = 1;
    }
    buf_free(&text); buf_free(&plain);
    return k > 0;
}
static void all_of(const struct telling *w, struct buf *b, const char *written) { if (w->as_is) puts_(b, written); else spoken(b, written); }
int tell_began(const struct telling *w) { return w->on; }
int tell_over(const struct telling *w) { return w->over; }
static void told_screen(struct telling *w, size_t sound)
{
    pthread_mutex_lock(&core_lock); w->s.rate = 1 + (long)(1 / pace_text); w->s.text = (long)w->words.n - (long)w->before; w->s.sound = (long)sound; pthread_mutex_unlock(&core_lock);
}
void tell_anew(struct telling *w) { w->before = w->words.n; w->at = w->tried = 0; told_screen(w, atomic_load(&w->s.sent)); }
void tell_cut(struct telling *w, const char *written)
{
    struct buf plain = { 0 }; const size_t end = spoken_so_far(&plain, written);
    if (plain.p && !plain.bad && end > w->at) { plain.p[end] = 0; free(w->unsaid); w->unsaid = strdup(plain.p + w->at); }
    w->broken = 1; buf_free(&plain);
}
/* W was cut while it was said: what was not heard of it goes to the run (run_cut), from the beginning of the sentence that was cut, so that at most a sentence is
 * heard twice and nothing that was still in the speaker is missed.  A: all that was written, NULL: the writing was cut too.  H: the bytes of w->words that were heard */
static void cut_rest(struct telling *w, const char *a, size_t h, int listen)
{
    struct buf r = { 0 }, plain = { 0 }; char more[OWN_MAX]; const size_t from = w->words.n ? spoken_sentences(w->words.p, h) : 0;
    if (w->left || w->words.bad) return;    /* (after ten minutes it had stopped by itself) */
    if (w->words.n) put(&r, w->words.p + from, w->words.n - from);
    if (a) all_of(w, &plain, a);
    const char *next = a ? plain.p && !plain.bad && plain.n > w->at ? plain.p + w->at : "" : w->unsaid ? w->unsaid : "";
    next += strspn(next, " \n");
    if (*next) { if (r.n) puts_(&r, " "); puts_(&r, next); }
    if (w->broken && r.n) { puts_(&r, " "); puts_(&r, own_say(more, sizeof more, OWN_MORE, NULL, NULL)); }
    char *heard = w->words.n ? strndup(w->words.p, h) : strdup("");
    if (heard && r.p && !r.bad && r.p[strspn(r.p, " \n")]) { run_cut(w->run, heard, from, r.p, listen); r.p = NULL; }
    free(heard); buf_free(&plain); if (r.p) buf_free(&r);
}

/* The next piece of TEXT.  It is asked for as soon as the one before is there and half a minute of it at most is still to play (speech_data), so none is
 * paid for that nobody waits for, and what plays bridges the wait.  AHEAD: its sound is held until the AI is known to use no tool after it, and nothing is said
 * or known of the voice if it does: the voice needs as long for its first sound as the AI for the rest of a short answer, so the two wait at the same time */
static void tell_piece(struct telling *w, const char *text, int ahead)
{
    size_t before = atomic_load(&w->s.sent), n = 0; const int gap = !w->at || strchr(" \n", text[w->at - 1]); const long long end_was = question_end;
    if ((w->s.speed = speed_now()) != pace_speed) { pace_text *= (double)w->s.speed / pace_speed; pace_speed = w->s.speed; told_screen(w, before); }
    if (!w->on) {
        w->on = 1; w->s.gen = w->run; w->s.screen = w->screen; told_screen(w, 0); w->o = service_of(SAY, &w->then); run_pace.thought = limit_now();
        w->hears = !ahead && !pthread_create(&w->ear, NULL, listening, &w->s);
        if (!at_home(w->o)) run_colour(w->run, 0);
    }
    question_end = 0;                       /* also why there is no answer is to be heard */
    w->left = before / (SPEECH_RATE * 2 / 1000) >= (size_t)patience(ALOUD_S);
    char more[OWN_MAX]; const char *now = w->left ? own_say(more, sizeof more, OWN_MORE, NULL, NULL) : text + w->at;
    w->s.more = w->words.n > 0; w->s.held = ahead ? w : NULL;
    ask_hurry = w->then >= 0; w->t = say_piece(w->o, now, &w->s, &n); ask_hurry = 0;
    if (w->t && w->t != T_CUT && atomic_load(&w->s.sent) == before && w->then >= 0) {
        fprintf(stderr, "direct: speaking: the other service instead\n");
        run_colour(w->run, at_home(w->then)); w->o = w->then; w->then = -1;
        w->t = say_piece(w->o, now, &w->s, &n);
    }
    if (w->s.held) { w->s.held = NULL; w->on = 0; w->t = T_NONE; question_end = end_was; return; }      /* (the whole of it is said as if this had not been) */
    if (!w->left) { if (w->words.n && gap) puts_(&w->words, " "); put(&w->words, now, n); w->at += n; }
    size_t sent = atomic_load(&w->s.sent);
    if ((w->over = w->t || w->left) || sent == before) return;
    put(&w->marks, &(struct mark){ w->words.n, sent }, sizeof(struct mark)); if (n > 30) pace_text = (double)n / (double)(sent - before);
    told_screen(w, sent);
}
/* WRITTEN, or what of it stays as it is, on the Show's screen.  While the request is still open (run_open) it is kept for the first sound (speech_data) */
static void tell_screen(struct telling *w, const char *written, int all)
{
    struct buf b = { 0 }; const int open = run_open();
    if (w->as_is) puts_(&b, written); else if (all) spoken_lines(&b, written); else { size_t n = spoken_lines_so_far(&b, written); if (b.p && !b.bad) b.p[n] = 0; }
    const char *text = b.n && !b.bad ? b.p : all ? written : "";
    free(w->s.show); w->s.show = open ? strdup(text) : NULL;
    pthread_mutex_lock(&core_lock); if (!open && w->run == run_gen) screen_words(SCREEN_WORDS_REPLY, text); pthread_mutex_unlock(&core_lock);
    buf_free(&b);
}
int tell_more(struct telling *w, const char *written, enum tell how)
{
    struct buf plain = { 0 }; size_t end; const int part = how == TELL_GROWS || how == TELL_SURE;
    if (w->over) return 1;
    if (part && w->on && core_tts_queued() > SOON_S * SPEECH_RATE * 2 && strlen(written) < w->at + speech_of(w->o)->most) return 0;
    if (how == TELL_ALL) all_of(w, &plain, written); else end = spoken_so_far(&plain, written);
    const char *text = plain.n && !plain.bad ? plain.p : how == TELL_ALL && !w->at ? written : "";       /* (nothing but a picture: the voice has a word for it) */
    if (how == TELL_ALL) { end = strlen(text); w->asks = reply_asks(text); } else if (*text) plain.p[end] = 0; else end = 0;
    const int now = !part || w->on || end >= (how == TELL_SURE ? FIRST_LEAST : ASIDE_LEAST), ahead = !now && how == TELL_GROWS && w->writes && !w->tried && end >= bytes_of(AHEAD_MS);
    if ((now || ahead) && !w->on && !run_paused()) { w->over = 1; w->t = T_CUT; buf_free(&plain); return 1; }
    if (w->screen && now && (how == TELL_ALL || end > w->at)) tell_screen(w, written, how == TELL_ALL);
    if (ahead) { w->tried = 1; w->ahead = written; }
    if (now || ahead)
        for (int more = 1; more && !w->over && w->at < end; more = !part) {
            w->at += strspn(text + w->at, " \n");
            if (w->at < end) tell_piece(w, text, ahead);
        }
    buf_free(&plain);
    return w->over;
}
/* No voice said any of it: the Echo's own sentence for why, whose sound was kept while the voice worked (direct_kept.h).  It goes the way of every reply, so its
 * speed, the wake word that cuts it and the Show's words are those of any.  Never for what nobody asked for: a reminder rings instead */
static void tell_kept(struct telling *w)
{
    struct buf pcm = { 0 }; char words[OWN_MAX]; struct speech *s = &w->s;
    if (!w->t || w->t == T_CUT || s->began || w->unasked || !run_sure() || kept_get(w->t, &pcm, words, sizeof words)) return;
    fprintf(stderr, "direct: speaking: no voice (%s): said by the sound that was kept for it\n", troubles[w->t].id);
    pthread_mutex_lock(&core_lock); if (w->screen && w->run == run_gen) screen_words(SCREEN_WORDS_REPLY, words); pthread_mutex_unlock(&core_lock);
    w->kept = 1; s->odd = 0; run_pace.end = 0; stretch_begin(&bent, SPEECH_RATE, 1);       /* (nobody's voice took that long) */
    for (size_t at = 0, n; at < pcm.n; at += n) { n = pcm.n - at < SPEECH_PIECE ? pcm.n - at : SPEECH_PIECE; if (speech_data(s, pcm.p + at, n)) break; }       /* (in pieces: a cut is heard at once) */
    if (s->began) stretch_end(&bent, to_speaker, s);
    buf_free(&pcm);
}
int tell_end(struct telling *w, const char *a, const char *sorry, int listen, char **heard)
{
    const char *written = a ? a : sorry; struct speech *s = &w->s;
    if (!a) tell_anew(w);
    tell_more(w, written, TELL_ALL);
    if (w->t) health_noted(w->t, "Speaking");
    tell_kept(w);
    if (listen && !w->over && s->began && w->asks) {      /* (as Home Assistant's continue_conversation) */
        pthread_mutex_lock(&core_lock); if (w->run == run_gen && !core_tts_flushing()) core_restart_after(); pthread_mutex_unlock(&core_lock);
    }
    atomic_store(&s->all, 1); if (w->hears) pthread_join(w->ear, NULL);
    const struct mark *m = (const struct mark *)(const void *)w->marks.p; const size_t k = w->marks.n / sizeof *m, end = k ? m[k - 1].sound : 0;
    if (w->left && s->heard > end) s->heard = end;      /* (what plays then is that there is more) */
    const size_t h = w->words.n && !w->words.bad && !w->marks.bad && !w->kept ? heard_of(w->words.p, m, k, s->heard, pace_text) : 0;     /* the bytes of w->words that were heard: none of them where the kept sentence was said in their place */
    if (heard) {
        struct buf b = { 0 };
        if (!w->over && !s->cut) { if (w->before) { put(&b, w->words.p, w->before); if (written[0]) puts_(&b, " "); } puts_(&b, written); }
        else if (w->words.n && !w->words.bad && !w->marks.bad) {
            put(&b, w->words.p, h); if (w->left && !w->t && !s->cut) { char more[OWN_MAX]; puts_(&b, " "); puts_(&b, own_say(more, sizeof more, OWN_MORE, NULL, NULL)); }
        }
        *heard = b.bad ? NULL : b.p ? b.p : strdup("");
    }
    if (s->cut && s->began && !w->marks.bad && !w->kept) cut_rest(w, a, h, listen);
    if (s->began) core_tts_end();           /* also for one cut short: main.c waits for it before the next run */
    buf_free(&w->words); buf_free(&w->marks); free(w->unsaid); w->unsaid = NULL; free(s->show); s->show = NULL;
    return s->began;
}
int reply_say(unsigned run, const char *text) { struct telling w = { .run = run, .screen = 1 }; return tell_end(&w, text, "", 0, NULL); }
