/* See direct_shared.h.  The file: a line for each, "<number> <text>", between them "*" for a noticed one, "-" for one that is gone and "@<unix time>" of its
 * last change */
#include "direct_shared.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "clock.h"
#include "statefile.h"
#include "../third_party/monocypher.h"

#define AHEAD 120                           /* s: how far another Echo's clock may be ahead */

static void path_of(const struct shared *s, char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", s->file); }
/* What TEXT is known by; the text of one that is gone is that already */
static void mark(const char *text, char out[ENTRY_MARK])
{
    uint8_t h[8]; crypto_blake2b_ctx sum;
    if (text[0] == '#' && strlen(text) == ENTRY_MARK - 1 && strspn(text + 1, "0123456789abcdef") == ENTRY_MARK - 2) { memcpy(out, text, ENTRY_MARK); return; }
    crypto_blake2b_init(&sum, sizeof h);
    for (; *text; text++) { uint8_t c = (uint8_t)(*text >= 'A' && *text <= 'Z' ? *text + 32 : *text); crypto_blake2b_update(&sum, &c, 1); }      /* (of any length: what is looked for may be longer than an entry) */
    crypto_blake2b_final(&sum, h); out[0] = '#';
    for (int k = 0; k < 8; k++) snprintf(out + 1 + 2 * k, 3, "%02x", h[k]);
}
static void marked(struct entry *x) { mark(x->text, x->mark); if (x->gone) memcpy(x->text, x->mark, ENTRY_MARK); }
static int by_mark(const struct shared *s, const char *m) { int i = 0; while (i < s->n && strcmp(s->e[i].mark, m)) i++; return i < s->n ? i : -1; }
/* X counts, not Y; of the same moment each Echo picks the same */
static int later(const struct entry *x, const struct entry *y)
{
    return x->at != y->at ? x->at > y->at : x->gone != y->gone ? x->gone : x->noticed != y->noticed ? y->noticed : strcmp(x->text, y->text) > 0;
}

void shared_open(struct shared *s)
{
    char p[300], line[ENTRY_TEXT + 50]; FILE *f;
    pthread_mutex_lock(&s->lock); path_of(s, p, sizeof p);
    if (s->loaded || !(f = fopen(p, "r"))) { s->loaded = 1; return; }
    while (s->n < ENTRIES + ENTRIES_GONE && fgets(line, sizeof line, f)) {
        struct entry x = { .at = 1 }; char *c; line[strcspn(line, "\n")] = 0; x.number = (int)strtol(line, &c, 10);
        if (c == line) continue;
        if (*c == '*') { x.noticed = 1; c++; }
        if (*c == '-') { x.gone = 1; c++; }
        if (*c == '@') x.at = strtoll(c + 1, &c, 10);
        if (*c != ' ' || !c[1]) continue;
        snprintf(x.text, sizeof x.text, "%s", c + 1); marked(&x);
        int i = by_mark(s, x.mark); if (i < 0) s->e[s->n++] = x; else if (later(&x, &s->e[i])) s->e[i] = x;     /* (two of one, from another version: in shared_sum they would cancel out) */
    }
    fclose(f); s->loaded = 1;
}
void shared_close(struct shared *s) { pthread_mutex_unlock(&s->lock); }
int shared_keep(struct shared *s)
{
    char p[300]; struct buf b = { 0 }; int rc = -1; path_of(s, p, sizeof p);
    for (int i = 0; i < s->n; i++) { putf(&b, "%d%s%s@%lld ", s->e[i].number, s->e[i].noticed ? "*" : "", s->e[i].gone ? "-" : "", s->e[i].at); puts_(&b, s->e[i].text); puts_(&b, "\n"); }
    if (!b.bad) rc = statefile_write(p, 0600, b.p ? b.p : "", b.n);
    buf_free(&b);
    return rc;
}
const char *shared_text(const char *text, char t[ENTRY_TEXT + 1])
{
    while (*text == ' ') text++;
    if (!*text) return "there is nothing to remember";
    if (strlen(text) > ENTRY_TEXT) return "too long: at most 200 letters, so say it shorter or in two";
    strcpy(t, text); for (char *c = t; *c; c++) if ((unsigned char)*c < 0x20) *c = ' ';
    return NULL;
}

static void take_out(struct shared *s, int i) { memmove(&s->e[i], &s->e[i + 1], (size_t)(--s->n - i) * sizeof *s->e); }
int shared_find(const struct shared *s, const char *text) { char m[ENTRY_MARK]; mark(text, m); return by_mark(s, m); }
static int older(const struct entry *x, const struct entry *y) { return x->at != y->at ? x->at < y->at : strcmp(x->mark, y->mark) < 0; }
int shared_count(const struct shared *s, int gone, int noticed, int *oldest)
{
    int c = 0; *oldest = -1;
    for (int i = 0; i < s->n; i++) if (s->e[i].gone == gone && (!noticed || s->e[i].noticed)) { c++; if (*oldest < 0 || older(&s->e[i], &s->e[*oldest])) *oldest = i; }
    return c;
}
void shared_changed(struct entry *x) { long long now = time(NULL); x->at = now > x->at ? now : x->at + 1; }
void shared_drop(struct shared *s, int i)
{
    int old; s->e[i].gone = 1; marked(&s->e[i]); shared_changed(&s->e[i]);
    if (shared_count(s, 1, 0, &old) > s->gone) take_out(s, old);
}
/* X, there now: in the place of the one with its text that is gone, else at the end */
static struct entry *there(struct shared *s, struct entry x)
{
    int i = by_mark(s, x.mark); x.number = 1; x.gone = 0;
    if (i >= 0) { if (x.at <= s->e[i].at) x.at = s->e[i].at + 1; take_out(s, i); }
    for (int k = 0; k < s->n; k++) if (!s->e[k].gone && s->e[k].number >= x.number) x.number = s->e[k].number + 1;
    s->e[s->n] = x;
    return &s->e[s->n++];
}
struct entry *shared_add(struct shared *s, const char *text, int noticed)
{
    struct entry x = { .noticed = noticed, .at = time(NULL) };
    snprintf(x.text, sizeof x.text, "%s", text); marked(&x);
    return there(s, x);
}

/* ---------------------------------------------------------------- the same on all paired Echos */

void shared_sum(struct shared *s, char out[SHARED_SUM])
{
    uint8_t all[8] = { 0 }, one[8]; char t[ENTRY_TEXT + 40];
    shared_open(s);
    if (clock_synced()) {                   /* one of ours from when the clock was wrong: the others would never take it as it is */
        int some = 0; long long now = time(NULL);
        for (int i = 0; i < s->n; i++) if (s->e[i].at > now + AHEAD) { s->e[i].at = now; some = 1; }
        if (some) shared_keep(s);
    }
    for (int i = 0; i < s->n; i++) {        /* (in whatever order they are) */
        int l = snprintf(t, sizeof t, "%d%d@%lld %s", s->e[i].noticed, s->e[i].gone, s->e[i].at, s->e[i].text);
        crypto_blake2b(one, sizeof one, (const uint8_t *)t, (size_t)l); for (int k = 0; k < 8; k++) all[k] ^= one[k];
    }
    shared_close(s);
    for (int k = 0; k < 8; k++) snprintf(out + 2 * k, 3, "%02x", all[k]);
}
int shared_give(struct shared *s, struct buf *b, const struct json *j, int list, int gone, size_t most)
{
    struct { char mark[ENTRY_MARK]; long long at; } *has = calloc(ENTRIES + ENTRIES_GONE, sizeof *has); int c = 0, h = 0; char t[ENTRY_TEXT + 1]; size_t from = b->n;
    shared_open(s); puts_(b, "[");
    if (list >= 0 && has) JSON_EACH(j, list, k) if (h < ENTRIES + ENTRIES_GONE && json_str(j, json_get(j, k, "text"), t, sizeof t)) { mark(t, has[h].mark); has[h++].at = json_int(j, json_get(j, k, "at"), 0); }
    for (int i = 0; i < s->n && has && (!most || b->n - from < most); i++) {
        const struct entry *x = &s->e[i]; int k = 0;
        if (x->gone && !gone) continue;
        while (k < h && (has[k].at < x->at || strcmp(has[k].mark, x->mark))) k++;
        if (k < h) continue;
        puts_(b, c++ ? ",{\"text\":" : "{\"text\":"); put_json(b, x->text); putf(b, ",\"at\":%lld,\"noticed\":%s,\"gone\":%s}", x->at, x->noticed ? "true" : "false", x->gone ? "true" : "false");
    }
    puts_(b, "]");
    shared_close(s); free(has);
    return c;
}
void shared_take(struct shared *s, const struct json *j, int list)
{
    char t[ENTRY_TEXT + 1]; int some = 0, old; long long now = time(NULL);
    shared_open(s);
    JSON_EACH(j, list, k) {
        struct entry x = { .noticed = json_bool(j, json_get(j, k, "noticed"), 0), .gone = json_bool(j, json_get(j, k, "gone"), 0), .at = json_int(j, json_get(j, k, "at"), 1) };
        if (!json_str(j, json_get(j, k, "text"), t, sizeof t) || shared_text(t, x.text)) continue;
        if (x.at > now + AHEAD) x.at = now + AHEAD;     /* (its clock is wrong: not for ever the later one) */
        marked(&x); int i = by_mark(s, x.mark);
        if (i >= 0 && !later(&x, &s->e[i])) continue;
        if (x.gone) { if (i >= 0) take_out(s, i); s->e[s->n++] = x; if (shared_count(s, 1, 0, &old) > s->gone) take_out(s, old); }
        else if (i >= 0 && !s->e[i].gone) { x.number = s->e[i].number; s->e[i] = x; }
        else { if (x.noticed && s->noticed && shared_count(s, 0, 1, &old) >= s->noticed) shared_drop(s, old); there(s, x); if (shared_count(s, 0, 0, &old) > ENTRIES) take_out(s, old); }
        some = 1;
    }
    if (some) shared_keep(s);
    shared_close(s);
}
