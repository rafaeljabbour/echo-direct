/*
 * Words and timers over the screen (scene.h scene_words; issue #104): what was said and Home Assistant's reply, and
 * the running and ringing timers, as Alexa's own screens show them.  A layer of its own (android.c), see-through, over
 * the face, the music and any app, under the band, and hidden while the drawer is out: the drawer is what a finger is
 * on then.  Its picture is drawn here only when what it shows changes (the words, a timer's second); fading and a
 * ringing timer's pulse are the layer's own alpha (SurfaceControl.setAlpha), so they cost no pixels.
 *
 * One picture at a time: the words while they show (from speech to text until hold_s after the satellite is idle
 * again; a new request takes them away at once), else what rings, else the running timers (three, the one that ends
 * first on top).  Under them a shade over the whole layer, 75 % black, and all of it under an answer or a card,
 * so they stay readable over whatever the screen shows.  Text is the platform's (android.c: Skia, the system font, every script it covers), wrapped here at
 * spaces by the platform's own widths; what does not fit at the smallest size ends in the platform's ellipsis.
 *
 * Touches: the layer takes none (a SurfaceFlinger layer has no input), but over our own screen (the face, the music)
 * the scene gives them to it while it shows (scene_touch, words_tap), nothing under it gets them: a tap takes the words
 * away (hassmic too: "words clear"), hides the running timers until their list changes, or on a ringing one's Stop
 * stops it ("timer stop").  Over an app the panel is Android's (read beside it), so while they cover one the platform
 * grabs it for them (android.c, touch_grab, between touches only) and the same goes there: the app gets none of
 * those touches, and has them back once the words go, the timers are tapped away or the ring stops.  Where the panel
 * cannot be grabbed, a ring over an app brings our screen up, Stop and all, and the app back once it has stopped
 * ringing, as stock's alerts take the screen.  The top edge still pulls the drawer.
 *
 * A reply longer than the screen moves up a line at a time as it is spoken: by "wa", the byte the voice is at, else by the
 * time since it began.  One that comes in pieces keeps its size and its place as long as it fits, then takes the size of
 * a long one once: nothing jumps with every sentence.
 *
 * A card (scene.h "cd": what a tool found, as a table) stands on a panel of one size on the right, the words beside it in
 * a column on the left, from the top so that nothing moves when the answer comes, and both go together, after the longer of their times.  Without words it has the middle.
 *
 * Sizes in shares of the layer's height: the first try (an Echo Show 5, 2026-11-03, the text in a strip of 55 % at the
 * bottom, the reply at 15 % of it, four lines at most) was small and cut short on a screen black above it, so the
 * words take the whole layer, the reply from 14 % of its height down to 9 %, as many lines as fit, in the middle.
 */
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FADE_IN_MS   200
#define FADE_OUT_MS  600
#define STEP_MS      33                 /* while it fades: the layer's alpha only */
#define PULSE_STEP   66                 /* a ringing one's pulse: 15 transactions a second, each a composite of the
                                           whole screen; the 1.2 s cycle looks the same */
#define RING_AGAIN_MS 10000             /* our screen asked for again while the app keeps the front over a ring */
#define PULSE_MS     1200               /* a ringing timer: bright and dim by turns, a whole cycle */
#define PULSE_LOW    0.45f
#define SHADE        0xBF000000u        /* 75 % black, premultiplied (the layer is RGBA_8888) */
#define SHADE_WORDS  0xFF000000u        /* under an answer or a card nothing shines through: the face would be in their way */
#define HEARD_LINES  3
#define MARGIN       0.08f              /* of the height, above and below */
#define SIZE_MOST    0.14f
#define SIZE_LEAST   0.09f              /* read from three metres; more of it than fits moves along */
#define LINE_H       1.05f
#define ROW_H        1.15f              /* a card's rows, and the smallest of them: a week and a day fit */
#define ROW_AIR      1.6f               /* few of them stand further apart */
#define ROW_LEAST    0.0365f            /* (of the width: a Show 8 is less wide for its height) */
#define ROLL_MS      140                /* how soon a move is mostly done */
#define SLACK        0.4f               /* of a line may go into the margins before all of it has to move */
#define TIMED        14                 /* bytes a second, where nobody says how far the voice is */
#define SHOWN_TIMERS 3                  /* more is not read off a screen */
#define TEXT_MAX     1024

enum { W_NONE, W_WORDS, W_RING, W_TIMERS };

/* ---------------------------------------------------------------- messages (scene.h) */

int words_msg(struct scene *s, const char *cmd, const char *a)
{
    struct words *w = &s->wd;
    if (eq(cmd, "wo")) {
        int on = 0, t = 0, hold = 8;
        if (sscanf(a, "%d %d %d", &on, &t, &hold) >= 2) { w->on = on; w->timers_on = t; w->hold_s = hold < 0 ? 0 : hold; }
    } else if (eq(cmd, "wh")) snprintf(w->heard, sizeof w->heard, "%s", a);
    else if (eq(cmd, "wr")) snprintf(w->reply, sizeof w->reply, "%s", a);
    else if (eq(cmd, "w+")) { size_t n = strlen(w->reply); snprintf(w->reply + n, sizeof w->reply - n, "%s", a); }
    else if (eq(cmd, "wa")) { w->at = atol(a); w->at_told = 1; return 1; }        /* (no new picture by itself) */
    else if (eq(cmd, "cd")) {
        struct wcard *c = &w->card; int rows = 0; const char *tab = strchr(a, '\t'); memset(c, 0, sizeof *c); c->day = 7;
        sscanf(a, "%d %d %d %d", &rows, &c->more, &c->stays, &c->day);
        if (tab) { tab++; copy_field(c->title, sizeof c->title, &tab); copy_field(c->big, sizeof c->big, &tab); }
        if (c->day < 0 || c->day > 7) c->day = 7;
    } else if (eq(cmd, "cr")) {
        struct wcard *c = &w->card; const char *tab = strchr(a, '\t'); int state = 0, day = 7;
        if (c->n < WROWS && tab && sscanf(a, "%d %d", &state, &day) == 2) {
            tab++; copy_field(c->row[c->n].left, sizeof c->row[0].left, &tab); copy_field(c->row[c->n].right, sizeof c->row[0].right, &tab);
            c->row[c->n].state = state; c->row[c->n++].day = day < 0 || day > 7 ? 7 : day;
        }
    }
    else if (eq(cmd, "ws")) { long long ago = atoll(a); w->idle = ago >= 0; w->idle_at = s->now - (ago > 0 ? ago : 0); }
    else if (eq(cmd, "tl")) {                                   /* <n>\t<left ms> <total s> <active> <name>... */
        w->nt = 0; w->timers_hidden = 0;                        /* (tapped away: back with a change) */
        const char *tab = strchr(a, '\t'); char hd[32]; int n_ = 0;   /* "<n> <seq>", up to the first record */
        snprintf(hd, sizeof hd, "%.*s", (int)(tab ? tab - a : (long)strlen(a)), a);
        w->tl_seq = 0; sscanf(hd, "%d %u", &n_, &w->tl_seq);
        for (const char *p = strchr(a, '\t'); p && w->nt < WTIMERS; ) {
            const char *e = strchr(++p, '\t');                  /* one record, to the next tab */
            char rec[160]; snprintf(rec, sizeof rec, "%.*s", (int)(e ? e - p : (long)strlen(p)), p);
            long long left = 0; int total = 0, active = 0, k = 0;
            if (sscanf(rec, "%lld %d %d%n", &left, &total, &active, &k) == 3) {
                struct wtimer *t = &w->t[w->nt++];
                snprintf(t->name, sizeof t->name, "%s", rec[k] == ' ' ? rec + k + 1 : rec + k);
                t->total = total; t->active = active; t->left = left < 0 ? 0 : left; t->end = s->now + t->left;
            }
            p = e;
        }
    } else return 0;
    w->ver++;
    return 1;
}

/* ---------------------------------------------------------------- what shows */

static long long left_ms(const struct scene *s, const struct wtimer *t)
{
    long long l = t->active ? t->end - s->now : t->left;
    return l < 0 ? 0 : l;
}

static int carded(const struct words *w) { return w->card.n || w->card.title[0]; }
static int some(const struct words *w) { return w->heard[0] || w->reply[0] || carded(w); }
static int holds(const struct words *w) { return !w->hold_s ? 0 : carded(w) && w->card.stays > w->hold_s ? w->card.stays : w->hold_s; }

static int what(const struct scene *s)
{
    const struct words *w = &s->wd;
    if (w->on && some(w) && (!w->idle || !w->hold_s || s->now - w->idle_at < holds(w) * 1000LL)) return W_WORDS;
    if (w->timers_on && s->timers[0]) return W_RING;
    if (w->timers_on && w->nt && !w->timers_hidden) return W_TIMERS;
    return W_NONE;
}

static int by_left(const void *a, const void *b)
{
    const struct wtimer *x = a, *y = b;
    long long d = (x->active ? x->end : x->left + (1LL << 40)) - (y->active ? y->end : y->left + (1LL << 40));   /* paused last */
    return d < 0 ? -1 : d > 0;
}

/* the running timers in the order shown, their seconds as shown (rounded up: "5:00" as it starts) */
static int sorted(const struct scene *s, struct wtimer *t)
{
    int n = s->wd.nt;
    memcpy(t, s->wd.t, sizeof s->wd.t[0] * (size_t)n);
    qsort(t, (size_t)n, sizeof t[0], by_left);
    return n > SHOWN_TIMERS ? SHOWN_TIMERS : n;
}

static void words_layout(struct scene *s);
static int words_roll(struct scene *s);

int scene_words(struct scene *s, long long now, float *alpha, int *next_ms)
{
    struct words *w = &s->wd;
    s->now = now;
    float dt = w->alpha_at ? clampf((float)(now - w->alpha_at), 0, 2 * STEP_MS) : 0;   /* (a fade starts where it was, not
                                                                   from the last wait) */
    w->alpha_at = now;
    *next_ms = -1; *alpha = 0; w->shown = 0;
    if (!s->screen_on || drawer_open(s)) { w->alpha = 0; w->solid = 0; return 0; }   /* (back: it fades in again) */
    int k = what(s), redraw = 0;
    /* a ring over an app: our screen up, so that its Stop can be tapped; that app again once it has stopped ringing (not
     * when another took the screen meanwhile) */
    if (k == W_RING && w->grab < 0 && !scene_visible(s) && s->top[0] && (!w->ring_from[0] || now - w->ring_at >= RING_AGAIN_MS)) {
        if (!w->ring_from[0]) w->own_was = s->own_asked;       /* (asked again: the app that kept the front) */
        snprintf(w->ring_from, sizeof w->ring_from, "%s", s->top);
        send(s, "log a timer rings over %s: our screen up for its Stop", s->top);
        s->own_asked = 1; w->ring_at = now;                    /* (as ask_own, a choice the page made meanwhile kept) */
        go_home(s, V_FACE);
    } else if (k != W_RING && w->ring_from[0]) {
        s->own_asked = w->own_was;                              /* (the home app back after an app it was not) */
        if (is_home(s->top) && !on_its_way(s)) launch(s, w->ring_from, NULL);
        w->ring_from[0] = 0;
    }
    unsigned secs = 0;
    long long tick = 0;                                          /* a running timer's next second */
    if (k == W_TIMERS) {
        struct wtimer t[WTIMERS]; int n = sorted(s, t);
        for (int i = 0; i < n; i++) {
            long long l = left_ms(s, &t[i]);
            secs = secs * 31 + (unsigned)((l + 999) / 1000) * 2 + (unsigned)t[i].active;
            if (t[i].active && l > 0) { long long d = (l - 1) % 1000 + 1; if (!tick || d < tick) tick = d; }
        }
    }
    if (k != W_NONE && (k != w->pic || w->ver != w->pic_ver || secs != w->pic_secs)) {
        w->pic = k; w->pic_ver = w->ver; w->pic_secs = secs; redraw = 1;
    }
    int rolls = 0;                                               /* ms to the text's next step, 0: it stands */
    if (k == W_WORDS) {
        if (redraw) words_layout(s);
        float was = w->roll;
        rolls = words_roll(s);
        if (w->roll != was) redraw = 1;
    }
    if (k == W_NONE && w->pic == W_WORDS && !some(w)) w->alpha = 0;   /* a new request: gone at once */
    float target = k == W_NONE ? 0 : 1;
    if (k == W_RING) {
        float ph = (float)(now % PULSE_MS) / PULSE_MS;
        target = PULSE_LOW + (1 - PULSE_LOW) * (0.5f + 0.5f * cosf(6.2831853f * ph));
    }
    if (w->alpha < target) w->alpha = k == W_RING && w->alpha >= PULSE_LOW ? target : fminf(target, w->alpha + dt / FADE_IN_MS);
    else if (w->alpha > target) w->alpha = k == W_RING ? target : fmaxf(target, w->alpha - dt / FADE_OUT_MS);
    if (k == W_NONE && w->alpha <= 0) { w->pic = W_NONE; w->solid = 0; return 0; }
    *alpha = w->alpha; w->shown = k != W_NONE;
    if (!w->shown) w->solid = 0; else if (w->alpha >= 0.5f) w->solid = 1;   /* (a ring's pulse dips below: still solid) */
    if (k == W_RING) *next_ms = PULSE_STEP;
    else if (w->alpha != target) *next_ms = STEP_MS;
    else if (k == W_TIMERS && tick) *next_ms = (int)tick;
    else if (k == W_WORDS && w->idle && w->hold_s) *next_ms = (int)(w->idle_at + holds(w) * 1000LL - now);
    if (rolls && (*next_ms < 0 || rolls < *next_ms)) *next_ms = rolls;
    if (*next_ms == 0) *next_ms = 1;
    if (k == W_NONE) *next_ms = STEP_MS;                        /* (fading out) */
    return redraw ? 2 : 1;
}

/* ---------------------------------------------------------------- touches */

/* only once faded in past half: a tap meant for what is under words just coming is still that; over an app only while
 * the panel is ours (else the app has the touch too) */
int words_shown(const struct scene *s)
{
    return s->wd.shown && s->wd.solid && !drawer_open(s) && s->screen_on && (scene_visible(s) || s->wd.grab == 1);
}

void scene_words_grab(struct scene *s, int state) { s->wd.grab = state; }
int  scene_words_wants_grab(const struct scene *s)
{
    return s->wd.grab >= 0 && s->wd.shown && s->wd.solid && !drawer_open(s) && s->screen_on && !scene_visible(s);
}

void words_tap(struct scene *s, int x, int y)
{
    struct words *w = &s->wd;
    if (w->pic == W_WORDS) {                                    /* gone, here and in hassmic (a new UI gets none) */
        w->heard[0] = w->reply[0] = 0; memset(&w->card, 0, sizeof w->card); w->ver++;
        send(s, "words clear");
    } else if (w->pic == W_TIMERS) { w->timers_hidden = 1; send(s, "timers hide %u", w->tl_seq); }   /* (hassmic: the screen not held on) */
    else if (w->pic == W_RING && x >= w->stop.x0 && x < w->stop.x1 && y >= w->stop.y0 && y < w->stop.y1) send(s, "timer stop");
}

/* ---------------------------------------------------------------- drawing */

/* the width of n bytes of str as the platform draws them */
static float width(struct scene *s, const char *str, size_t n, float px, int bold)
{
    char b[TEXT_MAX];
    if (n >= sizeof b) n = sizeof b - 1;
    memcpy(b, str, n); b[n] = 0;
    return (float)text_measure(s, b, px, bold);
}

/* text wrapped to maxw at spaces (a word longer than a line: broken between code points), a tab a new line; begun at byte
 * p with n lines there already, up to max of them */
static int wrap(struct scene *s, const char *t, float px, float maxw, struct wline *out, int n, int p, int max)
{
    while (n < max) {
        while (t[p] == ' ' || t[p] == '\t') p++;
        if (!t[p]) break;
        int end = p, q = p;
        while (t[q] && t[q] != '\t') {
            int we = q + (int)strcspn(t + q, " \t");
            if (width(s, t + p, (size_t)(we - p), px, 0) > maxw) break;
            end = q = we;
            while (t[q] == ' ') q++;
        }
        if (end == p)                                           /* a word longer than the line */
            for (int c = p; t[c] && t[c] != ' ' && t[c] != '\t'; ) {
                int nx = c + 1;
                while ((t[nx] & 0xC0) == 0x80) nx++;
                if (end > p && width(s, t + p, (size_t)(nx - p), px, 0) > maxw) break;
                end = c = nx;
            }
        out[n++] = (struct wline){ p, end - p };
        p = end;
    }
    return n;
}

/* how wide it came out */
static float put_text(struct scene *s, struct gfx *g, const char *str, size_t n, float px, int bold, float maxw, float x, float y, uint32_t rgb, int alpha)
{
    char b[TEXT_MAX];
    if (n >= sizeof b) n = sizeof b - 1;
    while (n && ((unsigned char)str[n] & 0xC0) == 0x80) n--;    /* (a cut between code points) */
    memcpy(b, str, n); b[n] = 0;
    for (char *c = b; *c; c++) if (*c == '\t') *c = ' ';
    const struct ui_text *t = text_mask(s, b, px, bold, maxw);
    if (t) gfx_mask(g, (int)lroundf(x), (int)lroundf(y), t->m, t->w, t->h, t->stride, rgb, alpha);
    return t ? (float)t->w : 0;
}

/* the words' column: the whole width, or left of a card's panel */
struct column { float bar, x, w; };
static struct column column(const struct scene *s)
{
    float side = s->w * 0.05f, bar = fmaxf(3, s->w * 0.004f), right = carded(&s->wd) ? s->w * 0.57f : side;
    return (struct column){ side, side + bar * 4, s->w - side - bar * 4 - right };
}
static float heard_size(const struct scene *s, float size) { return carded(&s->wd) ? s->h * 0.065f : fmaxf(size * 0.62f, s->h * 0.065f); }

/* the lines of the reply, the largest that fit with what was said over them.  above: what that takes; fit: how many lines
 * there is room for once it has moved off */
static void words_layout(struct scene *s)
{
    struct words *w = &s->wd; const struct column c = column(s); const float H = (float)s->h, room = H * (1 - 2 * MARGIN), least = H * SIZE_LEAST;
    const int n = (int)strlen(w->reply); unsigned hash = 5381, was = 5381;
    for (int i = 0; i < n; i++) { if (i == w->was_n) was = hash; hash = hash * 33 + (unsigned char)w->reply[i]; }
    if (n <= w->was_n) was = hash;
    const int more = w->was_n && n >= w->was_n && was == w->was && w->laid == (unsigned)c.w;
    if (more && n == w->was_n) return;                          /* (idle now: nothing of it changed) */
    w->grown = more; w->was = hash; w->was_n = n; w->laid = (unsigned)c.w;
    if (!more) { w->roll = 0; w->roll_at = 0; w->at = 0; w->at_told = 0; }
    struct wline hl[HEARD_LINES + 1];
    for (float size = more ? w->size : H * (carded(w) ? 0.11f : SIZE_MOST); ; size *= 0.93f) {
        const int last = size <= least; if (last) size = least;
        const float hs = heard_size(s, size), lh = size * LINE_H; const int same = more && size == w->size;
        int nh = wrap(s, w->heard, hs, c.w, hl, 0, 0, HEARD_LINES);
        w->above = nh ? nh * hs * LINE_H + (n ? hs * 0.5f : 0) : 0;
        w->fit = (int)(room / lh);
        const int fits = (int)((room - w->above) / lh + SLACK), from = same && w->lines ? w->lines - 1 : 0;      /* (the last line may go on) */
        w->lines = wrap(s, w->reply, size, c.w, w->line, from, from ? w->line[from].a : 0, last ? WLINES : fits + 1);
        w->size = size;
        if (w->lines <= fits || last) {
            const float spare = fmaxf(-SLACK * lh, room - w->above - w->lines * lh);
            w->top = H * MARGIN + (carded(w) ? 0 : more ? fminf(w->top - H * MARGIN, spare) : spare / 2);
            return;
        }
        if (more) size = least;                                 /* one step, not one with every sentence */
    }
}

static int moves(const struct scene *s)                       /* the reply is longer than the screen */
{
    const struct words *w = &s->wd; const float lh = w->size * LINE_H;
    return w->lines > 1 && w->above + w->lines * lh > s->h * (1 - 2 * MARGIN) + SLACK * lh;
}
/* roll goes on to where the voice is, the line it speaks the second one: ms to the next step, 0: none before hassmic tells more */
static int words_roll(struct scene *s)
{
    struct words *w = &s->wd; const float lh = w->size * LINE_H; int k = 0, wait = 0;
    if (!moves(s)) return 0;
    if (!w->at_told) {
        long long since = face_talks(s), at = since ? (s->now - since) * TIMED / 1000 : 0;
        if (at > w->at) w->at = (long)at;
        if (since) wait = 250;
    }
    while (k + 1 < w->lines && w->line[k + 1].a <= w->at) k++;
    if (--k > w->lines - w->fit) k = w->lines - w->fit;
    const float to = k <= 0 ? 0 : w->above + k * lh, dt = w->roll_at ? clampf((float)(s->now - w->roll_at), 0, 2 * STEP_MS) : STEP_MS;
    if (w->roll == to) { w->roll_at = 0; return wait; }
    w->roll += (to - w->roll) * (1 - expf(-dt / ROLL_MS)); w->roll_at = s->now;
    if (fabsf(to - w->roll) < 0.7f) w->roll = to;
    return STEP_MS;
}

/* how much of a line from y to y + h is between the margins: one that comes or goes there fades */
static int shows(const struct scene *s, float y, float h)
{
    if (!moves(s)) return 255;
    float top = s->h * MARGIN, over = fmaxf(top - y, y + h - (s->h - top)), part = clampf(1 - over / h, 0, 1);
    return over <= 1 ? 255 : (int)(255 * part * part);
}

static void words_draw(struct scene *s, struct gfx *g)
{
    const struct words *w = &s->wd; const struct column c = column(s);
    const float hs = heard_size(s, w->size), lh = w->size * LINE_H; float y = w->top - w->roll;
    struct wline hl[HEARD_LINES + 1]; int nh = wrap(s, w->heard, hs, c.w, hl, 0, 0, HEARD_LINES + 1), a;
    for (int i = 0; i < nh && i < HEARD_LINES; i++, y += hs * LINE_H) {      /* the last one shown, cut: the rest after it, ellipsised */
        int n = i == HEARD_LINES - 1 && nh > HEARD_LINES ? (int)strlen(w->heard + hl[i].a) : hl[i].n;
        if (n > hl[i].n + 64) n = hl[i].n + 64;
        if ((a = shows(s, y, hs))) put_text(s, g, w->heard + hl[i].a, (size_t)n, hs, 0, c.w, c.x, y, DIM, a);
    }
    if (!w->lines) return;
    y = w->top - w->roll + w->above;
    float from = y + w->size * 0.15f, to = y + w->lines * lh - w->size * 0.2f;
    if (moves(s)) { from = fmaxf(from, s->h * MARGIN); to = fminf(to, s->h * (1 - MARGIN)); }
    for (int i = 0; i < w->lines; i++, y += lh)
        if (y > -lh && y < s->h && (a = shows(s, y, w->size))) put_text(s, g, w->reply + w->line[i].a, (size_t)w->line[i].n, w->size, 0, c.w, c.x, y, FG, a);
    gfx_rrect(g, c.bar, from, c.bar + (c.x - c.bar) / 4, to, (c.x - c.bar) / 8, CYAN, 255);   /* the band's listening colour */
}

/* a time, "15:00", as the clock of this screen has it */
static const char *right_text(const struct scene *s, char *b, size_t cap, const char *t)
{
    int h, m, n = 0;
    if (s->h12 && strlen(t) == 5 && sscanf(t, "%2d:%2d%n", &h, &m, &n) == 2 && n == 5) snprintf(b, cap, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
    else snprintf(b, cap, "%s", t);
    return b;
}

static float days_width(struct scene *s, int n, float rs)
{
    float dw = 0; char b[32];
    for (int i = 0; i < n; i++) if (s->wd.card.row[i].day < 7) { ui_day_short(b, sizeof b, s->wd.card.row[i].day, s->lang); dw = fmaxf(dw, width(s, b, strlen(b), rs, 0) + rs * 0.5f); }
    return dw;
}
static int rows_fit(struct scene *s, float rs, float w)        /* none of them is cut at its end */
{
    const struct wcard *c = &s->wd.card; char b[64]; w -= days_width(s, c->n, rs);
    for (int i = 0; i < c->n; i++) {
        const char *l = c->row[i].left, *r = right_text(s, b, sizeof b, c->row[i].right);
        if (width(s, l, strlen(l), rs, 0) + (r[0] ? width(s, r, strlen(r), rs, 0) + rs * 0.5f : 0) > w) return 0;
    }
    return 1;
}

static void card_draw(struct scene *s, struct gfx *g)
{
    const struct wcard *c = &s->wd.card; const float H = (float)s->h, W = (float)s->w, pw = W * 0.5f, pad = H * 0.045f;
    const float x0 = s->wd.heard[0] || s->wd.reply[0] ? W * 0.97f - pw : (W - pw) / 2, x = x0 + pad, w = pw - 2 * pad;
    const float y0 = H * 0.05f, inner = H - 2 * y0 - 2 * pad, ts = H * 0.08f, bs = H * 0.17f, head = c->big[0] ? bs * 1.1f : c->title[0] || c->day < 7 ? ts * 1.45f : 0;
    const char *title = c->day < 7 ? ui_day(c->day, s->lang) : c->title; char b[64]; float y = y0 + pad;
    gfx_rrect(g, x0, y0, x0 + pw, H - y0, H * 0.04f, SURF, 255);
    if (head > 0) {
        float bw = c->big[0] ? fminf(width(s, c->big, strlen(c->big), bs, 1), w * 0.6f) : 0;
        put_text(s, g, title, strlen(title), ts, 0, w - bw - (bw > 0 ? pad / 2 : 0), x, y + (c->big[0] ? (bs - ts) / 2 : 0), DIM, 255);
        if (bw > 0) put_text(s, g, c->big, strlen(c->big), bs, 1, w * 0.6f, x + w - bw, y, FG, 255);
        y += head;
    }
    /* rows as large as all of them fit, never smaller than is read; the last place says how many there are beyond */
    const float room = inner - head; int n = c->n, places; float rs = H * 0.1f, dw = 0;
    while (((places = (int)(room / (rs * ROW_H))) < n + (c->more > 0) || !rows_fit(s, rs, w)) && rs > W * ROW_LEAST) rs = fmaxf(W * ROW_LEAST, rs * 0.95f);
    int more = c->more; if (n + (more > 0) > places) { more += n - (places - 1); n = places - 1; }
    const float step = clampf(room / (float)(n + (more > 0) > 0 ? n + (more > 0) : 1), rs * ROW_H, rs * ROW_AIR);
    dw = days_width(s, n, rs);
    for (int i = 0; i < n; i++, y += step) {
        const int done = c->row[i].state == 1, now = c->row[i].state == 2; const uint32_t col = done ? FAINT : now ? CYAN : FG;
        right_text(s, b, sizeof b, c->row[i].right);
        const char *l = c->row[i].left; const float all = w - dw - rs * 0.5f;
        /* (both too long: the left one gives way first, down to half) */
        float rw = b[0] ? fminf(width(s, b, strlen(b), rs, 0), fmaxf(all / 2, all - width(s, l, strlen(l), rs, 0))) : 0, lw = rw > 0 ? all - rw : w - dw;
        if (rw > 0) put_text(s, g, b, strlen(b), rs, 0, rw, x + w - rw, y, done ? FAINT : now ? CYAN : DIM, 255);
        const float to = put_text(s, g, l, strlen(l), rs, 0, lw, x + dw, y, col, 255);
        if (done) { float m = y + rs * 0.54f; gfx_rrect(g, x + dw, m, x + dw + to, m + fmaxf(2, H * 0.005f), 1, FAINT, 255); }
        if (c->row[i].day < 7 && (!i || c->row[i].day != c->row[i - 1].day)) { ui_day_short(b, sizeof b, c->row[i].day, s->lang); put_text(s, g, b, strlen(b), rs, 0, dw, x, y, now ? CYAN : DIM, 255); }
    }
    if (more > 0) { snprintf(b, sizeof b, "+ %d", more); put_text(s, g, b, strlen(b), rs, 0, w, x + dw, y, DIM, 255); }
}

/* the time left and its unit (SI's symbols, the same in every language): "1:02:05" h, "4:59" min, under a minute the
 * seconds alone ("45" s: "0:45 min" reads slowly); ringing "0:00" and none */
static const char *clock_text(char *b, size_t cap, long long ms, int ringing)
{
    long long t = (ms + 999) / 1000;
    if (ringing) { snprintf(b, cap, "0:00"); return ""; }
    if (t >= 3600) { snprintf(b, cap, "%lld:%02lld:%02lld", t / 3600, t / 60 % 60, t % 60); return "h"; }
    if (t >= 60) { snprintf(b, cap, "%lld:%02lld", t / 60, t % 60); return "min"; }
    snprintf(b, cap, "%lld", t); return "s";
}

static void timers_draw(struct scene *s, struct gfx *g, int ringing)
{
    struct wtimer t[WTIMERS]; int n;
    if (ringing) { memset(t, 0, sizeof t[0]); n = 1; }
    else n = sorted(s, t);
    if (n <= 0) return;
    float H = (float)s->h, W = (float)s->w, margin = H * 0.08f, room = (H - 2 * margin) / n;
    float ts = ringing ? H * 0.28f : fminf(room * 0.55f, H * 0.34f), ns = fmaxf(ts * 0.26f, H * 0.065f), us = ts * 0.42f;   /* time, name, unit */
    float bh = fmaxf(4, H * 0.012f), bw = W * 0.5f, between = n > 1 ? ns * 0.9f : 0;
    float ph = ringing ? H * 0.15f : 0, pgap = ringing ? H * 0.06f : 0;                         /* the Stop pill */
    float block = ns * 1.1f + ts + bh * 2 + between, y0 = margin + fmaxf(0, (H - 2 * margin - block * n + between - ph - pgap) / 2);
    s->wd.stop = (struct rect){ 0, 0, 0, 0 };
    for (int i = 0; i < n; i++) {
        float y = y0 + i * block;
        long long l = left_ms(s, &t[i]);
        char clk[32], zero[32]; const char *unit = clock_text(clk, sizeof clk, l, ringing);
        uint32_t col = ringing ? ORANGE : t[i].active ? FG : FAINT;
        const char *name = ringing ? s->timers : t[i].name;     /* (ringing: every one that rings, "tea, 5 min") */
        if (name[0]) {
            float nw = width(s, name, strlen(name), ns, 0);
            put_text(s, g, name, strlen(name), ns, 0, W * 0.9f, (W - fminf(nw, W * 0.9f)) / 2, y, DIM, 255);
        }
        y += ns * 1.1f;
        /* placed by the width of the same text with every digit a 0, so a running clock keeps still */
        size_t k = 0; for (const char *c = clk; *c && k + 1 < sizeof zero; c++) zero[k++] = *c >= '0' && *c <= '9' ? '0' : *c;
        zero[k] = 0;
        float tw = width(s, zero, k, ts, 1), uw = unit[0] ? width(s, unit, strlen(unit), us, 0) : 0, sp = unit[0] ? ts * 0.12f : 0;
        float x = (W - tw - sp - uw) / 2;
        put_text(s, g, clk, strlen(clk), ts, 1, W, x, y, col, 255);
        /* the unit on the same baseline: each line's text is 0.8 of its height, centred in it */
        if (unit[0]) put_text(s, g, unit, strlen(unit), us, 0, W, x + tw + sp, y + 0.78f * ts - 0.78f * us, t[i].active || ringing ? DIM : FAINT, 255);
        y += ts + bh;
        float f = ringing || t[i].total <= 0 ? 1 : clampf((float)l / (t[i].total * 1000.0f), 0, 1);
        float bx = (W - bw) / 2;
        gfx_rrect(g, bx, y, bx + bw, y + bh, bh / 2, LINE, 255);   /* the track */
        if (f > 0) gfx_rrect(g, bx, y, bx + fmaxf(bh, bw * f), y + bh, bh / 2, ringing ? ORANGE : t[i].active ? CYAN : FAINT, 255);
        if (ringing) {                                          /* Stop, as the face's, large: tapped across the room's */
            float pw = fmaxf(W * 0.3f, ph * 3), px0 = (W - pw) / 2, py0 = y + bh + pgap;    /* reach */
            gfx_rrect(g, px0, py0, px0 + pw, py0 + ph, ph / 2, ORANGE, 255);
            float lw = width(s, "Stop", 4, ph * 0.6f, 1);
            put_text(s, g, "Stop", 4, ph * 0.6f, 1, pw, (W - lw) / 2, py0 + ph * 0.2f, 0x1A1D22, 255);
            /* (a finger's margin around it: a tap that lands a little off still stops it) */
            s->wd.stop = (struct rect){ (int)(px0 - H * 0.04f), (int)(py0 - H * 0.04f), (int)(px0 + pw + H * 0.04f), (int)(py0 + ph + H * 0.04f) };
        }
    }
}

void scene_words_draw(struct scene *s, struct gfx *g)
{
    const int words = s->wd.pic == W_WORDS;
    const uint32_t shade = words && (s->wd.reply[0] || carded(&s->wd)) ? SHADE_WORDS : SHADE;
    for (int y = 0; y < g->h; y++) {                            /* the shade: the layer's own alpha, not a blend */
        uint32_t *row = g->px + (size_t)y * g->stride;
        for (int x = 0; x < g->w; x++) row[x] = shade;
    }
    struct rect clip = g->clip;
    g->clip = (struct rect){ 0, 0, g->w, g->h };
    if (s->wd.pic == W_WORDS) { words_draw(s, g); if (carded(&s->wd)) card_draw(s, g); }
    else if (s->wd.pic == W_RING) timers_draw(s, g, 1);
    else if (s->wd.pic == W_TIMERS) timers_draw(s, g, 0);
    g->clip = clip;
}

void scene_words_lost(struct scene *s) { s->wd.pic = W_NONE; }
