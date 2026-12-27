#include "direct_spoken.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

/* Marks are taken out only where they are marks, by the rules Markdown has for it, a little stricter: an asterisk between numbers, in a name or
 * with a space beside it is one that was meant.  (Home Assistant's sentence-stream and Pipecat's strip_markdown came to the same after "2*3*4" was read
 * as "234".  Unlike those: code keeps its words, and a list's items end like sentences, so that the voice pauses between them) */

struct part { const char *p, *e; };         /* from P up to E */
static size_t left(const struct part *t) { return (size_t)(t->e - t->p); }
static int begins(const char *p, const char *e, const char *with) { size_t n = strlen(with); return (size_t)(e - p) >= n && !memcmp(p, with, n); }
static int ends(const char *from, const char *p, const char *with) { size_t n = strlen(with); return (size_t)(p - from) >= n && !memcmp(p - n, with, n); }
static int space(char c) { return c == ' ' || c == '\t'; }

/* The character at P, its bytes in *N; a broken one is a single byte */
static unsigned char_at(const char *p, const char *e, size_t *n)
{
    const unsigned char *s = (const unsigned char *)p; size_t k = s[0] >= 0xf0 ? 4 : s[0] >= 0xe0 ? 3 : s[0] >= 0xc0 ? 2 : 1; *n = 1;
    if (k == 1 || (size_t)(e - p) < k) return s[0];
    unsigned c = s[0] & (0x7fu >> k);
    for (size_t i = 1; i < k; i++) { if ((s[i] & 0xc0) != 0x80) return s[0]; c = c << 6 | (s[i] & 0x3f); }
    *n = k;
    return c;
}
static unsigned char_before(const char *from, const char *p)
{
    size_t n; const char *q = p;
    if (p == from) return ' ';
    do q--; while (q > from && p - q < 4 && ((unsigned char)*q & 0xc0) == 0x80);
    return char_at(q, p, &n);
}
/* A letter or a digit, of a script that has gaps between its words: Chinese and Japanese put their marks right beside the next word */
static int in_word(unsigned c)
{
    if (c < 0x80) return isalnum((int)c);
    return c != 0xa0 && c != 0xa1 && c != 0xab && c != 0xbb && c != 0xbf && c != 0x964 && c != 0x965 && !(c >= 0x2000 && c < 0x2070) && !(c >= 0x2e80 && c < 0xac00) && !(c >= 0xd7b0);
}

/* A picture, not a sign that is read: the musical ones stay (F\u266f) */
static int picture(unsigned c)
{
    return (c >= 0x1f000 && c <= 0x1faff) || (c >= 0x2600 && c <= 0x27bf && !(c >= 0x266d && c <= 0x266f)) || c == 0x2b50 || c == 0x2b55 || c == 0x2b1b || c == 0x2b1c ||
           c == 0x231a || c == 0x231b || (c >= 0x23e9 && c <= 0x23fa);
}
#define LIKE_A_PICTURE 0xfe0f               /* after a character: draw it so */
static size_t emoji(const char *p, const char *e)      /* the bytes of one with all that belongs to it, 0: there is none */
{
    size_t n, all = 0, k; unsigned c = char_at(p, e, &n);
    for (;;) {
        unsigned next = p + all + n < e ? char_at(p + all + n, e, &k) : 0;
        if (!picture(c) && !(c >= 0x2190 && next == LIKE_A_PICTURE)) return all;
        all += n;
        while (p + all < e && ((c = char_at(p + all, e, &n)) == LIKE_A_PICTURE || (c >= 0xe0020 && c <= 0xe007f) || c == 0x200d)) all += n;      /* (the joiner alone is Hindi's and Persian's too) */
        if (p + all >= e) return all;
    }
}

static void add(struct buf *b, const char *p, size_t n)
{
    while (n && space(*p) && (!b->n || strchr(" \n", b->p[b->n - 1]))) { p++; n--; }
    if (n) put(b, p, n);
}

/* The site of an address: "https://www.example.org:80/a?b" is "example.org" */
static void site(struct buf *b, const char *p, const char *e)
{
    for (const char *s = p; s + 3 <= e; s++) if (!memcmp(s, "://", 3)) { p = s + 3; break; }
    size_t n = 0; while (p + n < e && !strchr("/?#", p[n])) n++;
    for (size_t i = 0; i < n; i++) if (p[i] == '@') { p += i + 1; n -= i + 1; i = (size_t)-1; }
    if (n > 4 && !strncasecmp(p, "www.", 4)) { p += 4; n -= 4; }
    for (size_t i = n; i-- > 0 && (isdigit((unsigned char)p[i]) || p[i] == ':'); ) if (p[i] == ':') { n = i; break; }
    add(b, p, n);
}
static size_t address(const char *p, const char *e)    /* the bytes of one that begins at P, 0: none does */
{
    size_t n = begins(p, e, "https://") ? 8 : begins(p, e, "http://") ? 7 : begins(p, e, "www.") ? 4 : 0, from = n; int open = 0;
    if (!n || p + n >= e || !in_word(char_at(p + n, e, &(size_t){ 0 }))) return 0;
    for (; p + n < e; n++) {
        const char *q = p + n;
        if ((unsigned char)*q <= ' ' || strchr("<>\"|`", *q) || begins(q, e, "\u3000") || begins(q, e, "\u3001") || begins(q, e, "\u3002") || begins(q, e, "\u300d") || begins(q, e, "\uff09") || begins(q, e, "\uff0c") || begins(q, e, "\u201d") || begins(q, e, "\u2019")) break;
        if (*q == '(') open++; else if (*q == ')' && open-- <= 0) break;
    }
    while (n > from && strchr(".,;:!?'*_~]", p[n - 1])) n--;       /* the sentence's, not the address's */
    return n;
}

static void words(struct buf *b, const char *from, struct part t, int deep);

/* [WORDS](address), with P at the bracket: what follows it, NULL: it is something else */
static const char *link_(struct buf *b, const char *p, const char *e, int deep)
{
    const char *q = p + 1, *w; int open = 1;
    for (; q < e && open; q++) { if (*q == '\\' && q + 1 < e) q++; else if (*q == '[') open++; else if (*q == ']') open--; }
    if (open || q >= e || *q != '(') return NULL;
    w = q - 1; const char *to = ++q; int dots = 0;
    for (open = 1; q < e && open; q++) {
        if (*q == '(') open++; else if (*q == ')') open--;
        else if (*q == ' ' && !(q + 1 < e && strchr("\"'(", q[1]))) return NULL;        /* a title may follow, and nothing else has a space */
        else if (*q == ' ') { while (q < e && *q != ')') q++; if (q < e) q++; open = 0; break; }
        else dots |= strchr("/.:#", *q) != NULL;
    }
    if (open || !dots || q - to < 2) return NULL;
    words(b, p + 1, (struct part){ p + 1, w }, deep + 1);
    return q;
}
/* What stands between N marks C at P and their like: *IN, and what follows them; NULL: they are no such marks */
static const char *between(const char *from, const char *p, const char *e, char c, size_t n, struct part *in)
{
    unsigned before = char_before(from, p); size_t k; const char *q = p + n;
    if (q >= e || space(*q)) return NULL;
    if (c != '~' && in_word(before)) return NULL;
    while (q < e) {
        if (*q == '\\' && q + 1 < e) { q += 2; continue; }
        if (*q != c) { q++; continue; }
        size_t run = 1; while (q + run < e && q[run] == c) run++;
        const char *after = q + run;
        int word = after < e && in_word(char_at(after, e, &k));
        if ((run == n || (run == 3 && n < 3)) && !space(q[-1]) && (!word || (c == '*' && n > 1))) { *in = (struct part){ p + n, after - n }; return after; }
        q = after;
    }
    return NULL;
}

/* T's words, on one line; FROM: where the line begins, for what stands before T */
static void words(struct buf *b, const char *from, struct part t, int deep)
{
    int gone = 0;                           /* a picture was taken out here */
    while (t.p < t.e) {
        char c = *t.p; size_t n, run = 1; const char *q; struct part in; unsigned before = char_before(from, t.p);
        while (t.p + run < t.e && t.p[run] == c) run++;
        if (c == '\\' && left(&t) > 1 && strchr("*_#`[]~|", t.p[1])) { put(b, t.p + 1, 1); t.p += 2; continue; }
        if (c == '`' && !in_word(before)) {
            for (q = t.p + run; q < t.e; ) { size_t k = 0; while (q + k < t.e && q[k] == '`') k++; if (k == run) break; q += k ? k : 1; }
            if (q < t.e) { add(b, t.p + run, (size_t)(q - t.p) - run); t.p = q + run; continue; }
        }
        if ((c == '*' || c == '_') && run <= 3 && deep < 8 && (q = between(from, t.p, t.e, c, run, &in))) { words(b, from, in, deep + 1); t.p = q; continue; }
        if (c == '~' && run == 2 && (q = between(from, t.p, t.e, c, 2, &in))) { t.p = q; continue; }        /* struck out: taken back */
        if ((c == '[' || (c == '!' && left(&t) > 1 && t.p[1] == '[')) && deep < 8 && (q = link_(b, t.p + (c == '!'), t.e, deep))) { t.p = q; continue; }
        if (!in_word(before) && (n = address(t.p, t.e))) {
            if (before == '<' && t.p + n < t.e && t.p[n] == '>') { b->n--; site(b, t.p, t.p + n); n++; } else site(b, t.p, t.p + n);
            t.p += n; continue;
        }
        if ((n = emoji(t.p, t.e))) { t.p += n; gone = 1; continue; }
        unsigned u = char_at(t.p, t.e, &n);
        if (u == LIKE_A_PICTURE || u == 0x20e3) { t.p += n; continue; }        /* (a digit in a box is the digit) */
        if (gone && strchr(".,!?;:", c) && b->n && b->p[b->n - 1] == ' ') b->n--;
        if (c != ' ') gone = 0;
        if (c == '\t') add(b, " ", 1); else add(b, t.p, n);
        t.p += n;
    }
}

static int under_head(struct part t)        /* "|---|:-:|", between a table's head and its rows */
{
    int lines = 0;
    for (; t.p < t.e; t.p++) if (!strchr("|-: \t", *t.p)) return 0; else lines += *t.p == '-';
    return lines > 0;
}
static int rule(struct part t)              /* "---", "* * *" */
{
    char c = *t.p; int n = 0;
    if (!strchr("-*_=", c)) return 0;
    for (; t.p < t.e; t.p++) if (*t.p == c) n++; else if (!space(*t.p)) return 0;
    return n >= 3;
}
static void trim(struct part *t) { while (t->p < t->e && space(*t->p)) t->p++; while (t->p < t->e && (space(t->e[-1]) || t->e[-1] == '\r')) t->e--; }

/* Full stops of the scripts we know of.  The first five end a sentence only with a gap behind them, as in "3.5" and "x.org" */
static const char *const stops[] = { ".", "!", "?", "\u2026", "\u0589", "\u3002", "\uff01", "\uff1f", "\uff0e", "\uff61", "\u0964", "\u0965", "\u061f", "\u06d4", "\u1362", "\u1367", "\u104b", "\u17d4", "\u0f0d", NULL };
#define WITH_GAP 5
static const char *const closing[] = { "\"", "'", ")", "]", "\u201d", "\u201c", "\u2019", "\u2018", "\u00bb", "\u203a", "\u300d", "\u300f", "\uff09", "\u3011", "\u200f", NULL };
static const char *const pauses[] = { ",", ";", ":", "-", "\u2013", "\u2014", "\u3001", "\uff0c", "\uff1b", "\uff1a", "\u060c", "\u061b", NULL };
static size_t one_at(const char *p, const char *e, const char *const *of) { for (; *of; of++) if (begins(p, e, *of)) return strlen(*of); return 0; }
static size_t one_before(const char *from, const char *p, const char *const *of) { for (; *of; of++) if (ends(from, p, *of)) return strlen(*of); return 0; }

/* B is to go on with something that is not of the same sentence: a stop, where there is none yet */
static void stop(struct buf *b)
{
    if (b->bad || !b->n) return;
    const char *from = b->p, *p; size_t n;
    while (b->n && space(b->p[b->n - 1])) b->n--;
    p = from + b->n;
    while ((n = one_before(from, p, closing))) p -= n;
    if (p > from && !one_before(from, p, stops) && !one_before(from, p, pauses)) puts_(b, ".");
}

/* As spoken(), into OUT, which is empty, or for a SCREEN as spoken_lines().  Where in it S's last line begins, one that may still go on */
static size_t lines(struct buf *out, const char *s, int screen)
{
    const char *const gap = screen ? "\n" : " ";
    int code = 0, whole = 0; size_t last = 0;        /* whole: the last line was a heading or of a list */
    while (*s) {
        size_t n = strcspn(s, "\n"); struct part t = { s, s + n }; int item = 0; last = out->n;
        s += n + (s[n] == '\n'); trim(&t);
        if (begins(t.p, t.e, "```") || begins(t.p, t.e, "~~~")) {
            struct part rest = { t.p + 3, t.e };
            if (!memchr(rest.p, '`', left(&rest))) { if ((code = !code) && !screen) stop(out); whole = 1; continue; }        /* (```all on one line``` is no fence) */
        }
        if (code) { if (out->n) add(out, gap, 1); add(out, t.p, left(&t)); continue; }
        while (t.p < t.e && *t.p == '>' && (left(&t) == 1 || space(t.p[1]) || t.p[1] == '>')) { t.p++; trim(&t); }
        if (t.p == t.e) { whole = 1; continue; }        /* a new paragraph */
        if (rule(t) || (*t.p == '|' && under_head(t))) { whole = 1; continue; }
        size_t h = strspn(t.p, "#");
        if (h && h <= 6 && h < left(&t) && space(t.p[h])) {
            t.p += h; trim(&t); item = 1;
            const char *e = t.e; while (e > t.p && e[-1] == '#') e--;
            if (e < t.e && e > t.p && space(e[-1])) { t.e = e; trim(&t); }
        }
        size_t dot = begins(t.p, t.e, "\u2022") ? 3 : strchr("-*+", *t.p) ? 1 : 0;
        if (dot && dot < left(&t) && space(t.p[dot])) {
            t.p += dot; trim(&t); item = 1;
            if (left(&t) > 4 && *t.p == '[' && strchr(" xX", t.p[1]) && t.p[2] == ']' && space(t.p[3])) { t.p += 3; trim(&t); }
        } else if (!item) {
            size_t d = strspn(t.p, "0123456789");
            item = d && d < 4 && d + 1 < left(&t) && strchr(".)", t.p[d]) && space(t.p[d + 1]);
        }
        if ((whole || item) && !screen) stop(out);
        if (out->n) add(out, gap, 1);
        last = out->n;
        if (*t.p == '|' && left(&t) > 2 && t.e[-1] == '|') {        /* a table's row: its cells */
            int some = 0; item = 1;
            for (const char *p = t.p + 1, *q; p < t.e; p = q + 1) {
                q = memchr(p, '|', (size_t)(t.e - p)); if (!q) break;
                struct part cell = { p, q }; trim(&cell);
                if (cell.p < cell.e) { if (some++) put(out, ", ", 2); words(out, cell.p, cell, 0); }
            }
        } else words(out, t.p, t, 0);
        whole = item;
        if (s[-1] == '\n') last = out->n;
    }
    while (!out->bad && out->n && strchr(" \t\n", out->p[out->n - 1])) out->n--;
    return last < out->n ? last : out->n;
}
static void all_of(struct buf *b, const char *written, int screen)
{
    struct buf out = { 0 }; lines(&out, written, screen);
    if (out.n) put(b, out.p, out.n);
    b->bad |= out.bad; buf_free(&out);
}
void spoken(struct buf *b, const char *written) { all_of(b, written, 0); }
void spoken_lines(struct buf *b, const char *written) { all_of(b, written, 1); }

/* The end of the sentence that a stop at P ends, *SURE 0: it may be none ("Dr.", "3."); NULL: there is no stop, or it ends nothing ("3.5") */
static const char *sentence_end(const char *from, const char *p, const char *e, int *sure)
{
    const char *q = p, *w = p; size_t k, n; int gapless = 0, letters = 0;
    if (!one_at(p, e, stops)) return NULL;
    while ((k = one_at(q, e, stops))) { gapless |= one_at(q, e, stops + WITH_GAP) > 0; q += k; }
    for (; w > from && letters < 4 && in_word(char_before(from, w)); letters++) do w--; while (w > from && ((unsigned char)*w & 0xc0) == 0x80);
    *sure = gapless || q - p > 1 || *p != '.' || letters > 3 || (letters == 3 && *w >= 'a' && *w <= 'z');
    while ((n = one_at(q, e, closing))) q += n;
    return gapless || q == e || strchr(" \n\t", *q) ? q : NULL;
}
static size_t so_far(struct buf *b, const char *written, int screen)
{
    size_t n = strlen(written), end = 0, k; const char *p, *e, *line = strrchr(written, '\n'); int sure; struct buf w = { 0 };
    while (n && strchr("*_`~", written[n - 1])) n--;        /* (whether they close depends on what follows) */
    put(&w, written, n); b->n = 0; size_t last = w.p && !w.bad ? lines(b, w.p, screen) : 0; b->bad |= w.bad; buf_free(&w);
    if (b->bad || !b->n) return 0;
    /* Up to a mark in the last line, which may find its other half yet; a table's row is known by its end */
    e = b->p + b->n;
    for (p = b->p + last; p < e && !strchr(line ? line : written, '|') && !strchr("*_`[~", *p); ) p++;
    for (e = p, p = b->p; p < e; p += k) {
        const char *q = sentence_end(b->p, p, b->p + b->n, &sure);
        if (q && sure && q < e && q[strspn(q, " \n")]) end = (size_t)(q - b->p);       /* (with something after it) */
        if (q && q > p) k = (size_t)(q - p); else char_at(p, b->p + b->n, &k);
    }
    if (screen && last && last < b->n && b->p[last - 1] == '\n') last--;
    return screen && last > end ? last : end;       /* (a line that is over stays, with a stop or without) */
}
size_t spoken_so_far(struct buf *b, const char *written) { return so_far(b, written, 0); }
size_t spoken_lines_so_far(struct buf *b, const char *written) { return so_far(b, written, 1); }

/* Where a cut at N is not inside a character: up to three bytes before it.  In broken text, with more of such bytes than a character has, at N */
static size_t whole_character(const char *s, size_t n)
{
    size_t k = n;
    while (k && n - k < 3 && ((unsigned char)s[k] & 0xc0) == 0x80) k--;
    return ((unsigned char)s[k] & 0xc0) == 0x80 ? n : k;
}
size_t spoken_piece(const char *s, size_t most)
{
    size_t all = strlen(s), n, sentence = 0, gap = 0, k; int sure;
    if (all <= most) return all;
    const char *e = s + all, *p = s, *last = s + (most = whole_character(s, most));
    while (p < last) {
        const char *q = sentence_end(s, p, e, &sure);
        if (q && q > last) break;
        if (q) { sentence = (size_t)(q - s); p = q; continue; }
        if (space(*p) || *p == '\n') gap = (size_t)(p - s);
        char_at(p, e, &n); p += n;
        if ((k = one_at(p - n, e, pauses)) == 3 && p <= last) gap = (size_t)(p - s);       /* Chinese and Japanese have no gaps, but these */
    }
    return sentence ? sentence : gap ? gap : most ? most : all;
}
size_t spoken_sentences(const char *s, size_t n)
{
    size_t all = strlen(s), k, sentence = 0; int sure; const char *e = s + all, *p = s, *last = s + (n < all ? n : all);
    while (p < last) {
        const char *q = sentence_end(s, p, e, &sure);
        if (q && q > last) break;
        if (q) { sentence = (size_t)(q - s); p = q; } else { char_at(p, e, &k); p += k; }
    }
    return sentence;
}
size_t spoken_words(const char *s, size_t n)
{
    size_t all = strlen(s), at;
    if (n >= all) return all;
    for (at = n = whole_character(s, n); at && s[at] != ' ' && n - at < 60; ) at--;
    return s[at] == ' ' ? at : at ? n : 0;        /* (a script without gaps: a whole character) */
}
