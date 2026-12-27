/* Podcasts and audiobooks in direct mode: "play the latest Daily", "read me Treasure Island", "go on where I was".  No account, no key,
 * no computer.
 *
 * A show is found in a directory, which gets the words searched for and nothing else.  From there on it is between the
 * Echo and the show: its feed (RSS), from the address the directory gave, and the episode's file, which direct_player.c
 * plays.  A show that was heard is known by its feed: it is not searched for again.
 *
 * A book is a show whose feed says that it is a serial, as some podcasts do: it is heard from its first episode on, and the
 * end of one begins the next.  Of any other show the newest is heard, and only that.
 *
 * A feed may have thousands of episodes (32 MB, the largest of 179 popular ones, 2026-12-26), nearly always the newest
 * first.  It is read as it comes, a letter at a time into bounded fields, and left as soon as the newest are there: 335 kB
 * for twenty of them at most.  One in another order is read to its end, and only the newest are kept.
 *
 * Where somebody stopped is kept for each of the last shows, in state/direct-podcasts.json, on this Echo.
 *
 * P.lock is a leaf.  All that comes from the network is a stranger's: lengths checked, buffers bounded. */
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "a2dp_codec.h"
#include "clock.h"
#include "direct_match.h"
#include "direct_podcast.h"
#include "direct_state.h"
#include "duck.h"
#include "http.h"
#include "json.h"
#include "statefile.h"

static const char *const show_words[] = { "podcast", "podcasts", "show", "the", "a", "an", "episode", "latest", "newest", "of", "from", "by", "play", NULL };
#define ARTICLES "the", "a", "an", "der", "die", "das", "ein", "eine", "le", "la", "les", "un", "une", "el", "los", "las", "il", "lo", "de", "het", "een"
static const char *const articles[] = { ARTICLES, NULL };
static const char *const book_words[] = { ARTICLES, "book", "audiobook", "read", "me", "my", "of", "from", "by", "play", NULL };

/* The directories: what is found in one, its address, up to the words, where its answer, an array of shows by relevance, has what we need, and the
 * words that say only what kind of thing is meant.  begins: it finds a name by how it begins, without its article, and says HTTP 404 for none; else by
 * any of its words.  test: names a stand-in (tests/fake_direct_radio.py).
 *
 * Podcast Index is made for apps and open source, and says of this very request that it needs no key
 * (podcastindex-org.github.io/docs-api, "Apple Replacement: Search").  Apple's own directory, whose answers look the same, may only be used to
 * promote Apple's store (performance-partners.apple.com/search-api, "Legal").
 *
 * LibriVox has books that are free to all, read by volunteers, and a feed for each (librivox.org/api/info, no key) */
static const struct directory { const char *kind, *ask, *shows, *name, *by, *feed, *language, *test, *none; const char *const *fillers; int begins; } directories[] = {
    { "podcast", "https://api.podcastindex.org/search?term=", "results", "collectionName", "artistName", "feedUrl", NULL, "HASSMIC_PODCAST_DIRECTORY",
      "no podcast of that name was found; try its exact name, and who makes it", show_words, 0 },
    { "book", "https://librivox.org/api/feed/audiobooks?format=json&limit=50&fields=%7Btitle,language,url_rss,authors%7D&title=%5E", "books", "title", "authors", "url_rss", "language", "HASSMIC_BOOK_DIRECTORY",
      "no free audiobook of that title was found; try its full title as it is printed. There are only books old enough to be free to all", book_words, 1 },
};
#define DIRECTORIES (int)(sizeof directories / sizeof *directories)
static int directory_of(const char *kind) { int d = DIRECTORIES - 1; while (d >= 0 && strcmp(directories[d].kind, kind)) d--; return d; }       /* -1: none is of that kind */

#define SHOWS_MAX 20                        /* shows whose place is kept */
struct show { char name[120], by[120], feed[1000]; int of, serial; };      /* of: the directory; serial: its feed says so */
struct heard { struct show s; struct tune t; int ended; };              /* the episode heard last, and where */

static struct { pthread_mutex_t lock; struct heard h[SHOWS_MAX]; int n; struct show now; char last[40]; int reads; } P = { .lock = PTHREAD_MUTEX_INITIALIZER };      /* h: the one heard last first; now: whose episodes the player has; last: of a serial, the last of them, when there may be more after it, else ""; reads: these are being looked for */
static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;      /* before P.lock */

/* ---------------------------------------------------------------- a feed, as it comes */

struct feed {
    enum { TEXT, TAG, REMARK, CDATA } in; int run; char quote;      /* run: of what ends a remark or a CDATA */
    char tag[1800]; size_t ntag;                                    /* cut where it is longer */
    char text[1200]; size_t ntext; int item, wanted;                /* wanted: the text of this element is one of ours */
    char guid[1000], type[40]; struct tune e;
    const char *seek; int found, unplayable;                        /* seek: the id of an episode whose neighbours are wanted, NULL: the newest */
    struct tune list[TUNES_MAX]; int n;
    int serial, number; struct { long long date; int number; } first;       /* number: which of the serial's this one says it is; first: of what the feed began with */
    int back, cut;                                                  /* back: what comes first belongs last (backwards); cut: the rest of it did not come */
};

/* the text at S as words to show: entities read, only whole UTF-8, one space where there was any */
static void plain(char *s)
{
    static const struct { const char *name; char c; } ent[] = { { "amp;", '&' }, { "lt;", '<' }, { "gt;", '>' }, { "quot;", '"' }, { "apos;", '\'' } };
    const unsigned char *p = (const unsigned char *)s; char *o = s; int gap = 0;
    while (*p) {
        unsigned c = *p; unsigned char u[4]; int n = 1;
        if (c == '&') {
            size_t i = 0; while (i < 5 && strncmp((const char *)p + 1, ent[i].name, strlen(ent[i].name))) i++;
            char *end = NULL; unsigned long v = 0;
            if (i < 5) { c = (unsigned char)ent[i].c; p += strlen(ent[i].name); }
            else if (p[1] == '#' && (v = p[2] == 'x' || p[2] == 'X' ? strtoul((const char *)p + 3, &end, 16) : strtoul((const char *)p + 2, &end, 10)) && *end == ';' && v < 0x110000 && (v < 0xd800 || v > 0xdfff)) { c = (unsigned)v; p = (const unsigned char *)end; }
            p++;
            if (c < 0x80) u[0] = (unsigned char)c;
            else if (c < 0x800) { n = 2; u[0] = (unsigned char)(0xc0 | c >> 6); u[1] = (unsigned char)(0x80 | (c & 63)); }
            else if (c < 0x10000) { n = 3; u[0] = (unsigned char)(0xe0 | c >> 12); u[1] = (unsigned char)(0x80 | (c >> 6 & 63)); u[2] = (unsigned char)(0x80 | (c & 63)); }
            else { n = 4; u[0] = (unsigned char)(0xf0 | c >> 18); u[1] = (unsigned char)(0x80 | (c >> 12 & 63)); u[2] = (unsigned char)(0x80 | (c >> 6 & 63)); u[3] = (unsigned char)(0x80 | (c & 63)); }
        } else {
            n = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
            for (int i = 1; i < n; i++) if ((p[i] & 0xc0) != 0x80) n = 0;
            if (!n) { p++; continue; }
            memcpy(u, p, (size_t)n); p += n;
        }
        if (n == 1 && (u[0] <= ' ' || u[0] == 0x7f)) { gap = o > s; continue; }
        if (gap) *o++ = ' ', gap = 0;       /* (never longer than what was read) */
        memcpy(o, u, (size_t)n); o += n;
    }
    *o = 0;
}
/* cut to CAP between two letters */
static void fit(char *out, size_t cap, const char *s)
{
    size_t n = strlen(s); if (n >= cap) { n = cap - 1; while (n && (s[n] & 0xc0) == 0x80) n--; }
    memcpy(out, s, n); out[n] = 0;
}
static void id_of(const char *s, char id[40])           /* what an episode is known by: its own ids are of any length */
{
    uint64_t h = 14695981039346656037ull; for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
    snprintf(id, 40, "%016llx", (unsigned long long)h);
}
/* "Sat, 26 Dec 2026 06:00:00 -0500", "2026-12-26T06:00:00-05:00"; 0: neither */
static long long date_of(const char *s)
{
    static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec"; struct tm tm = { 0 }; char m[4] = "", z[8] = ""; int n = 0, off = 0;
    const char *c = strchr(s, ','); if (c) s = c + 1;
    if (sscanf(s, " %d-%d-%d%*1[T ]%d:%d%n", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &n) == 5) tm.tm_mon--;
    else {
        if (n = 0, sscanf(s, " %d %3s%*[a-z] %d %d:%d%n", &tm.tm_mday, m, &tm.tm_year, &tm.tm_hour, &tm.tm_min, &n) != 5 && (n = 0, sscanf(s, " %d %3s %d %d:%d%n", &tm.tm_mday, m, &tm.tm_year, &tm.tm_hour, &tm.tm_min, &n) != 5)) return 0;
        const char *k = strlen(m) == 3 ? strstr(mon, m) : NULL;
        if (!k) return 0;
        tm.tm_mon = (int)(k - mon) / 3;
    }
    s += n; if (*s == ':') { tm.tm_sec = atoi(s + 1); s += strspn(s, ":0123456789."); }
    sscanf(s, " %7s", z);
    if (*z == '+' || *z == '-') { int h = 0, mi = 0; if (sscanf(z + 1, "%2d:%2d", &h, &mi) == 2 || sscanf(z + 1, "%2d%2d", &h, &mi) >= 1) off = (h * 60 + mi) * (*z == '-' ? -60 : 60); }
    else if (*z && strchr("ECMP", *z) && z[1] && z[2] == 'T') off = -3600 * ((int)(strchr("ECMP", *z) - "ECMP") + 5 - (z[1] == 'D'));      /* (the only names the format has besides GMT) */
    if (tm.tm_year < 100) tm.tm_year += 2000;
    if (tm.tm_year < 1970 || tm.tm_year > 2200 || tm.tm_mon < 0 || tm.tm_mon > 11 || tm.tm_mday < 1 || tm.tm_mday > 31) return 0;
    tm.tm_year -= 1900;
    return (long long)timegm(&tm) - off;
}
static int secs_of(const char *s) { long v = 0; for (int i = 0; i < 3 && isdigit((unsigned char)*s); i++) { char *e; long n = strtol(s, &e, 10); if (n < 0 || n > 360000) return 0; v = v * 60 + n; s = *e == ':' ? e + 1 : ""; } return v < 360000 ? (int)v : 0; }

static void attribute(const char *tag, const char *name, char *out, size_t cap)
{
    size_t l = strlen(name); out[0] = 0;
    for (const char *p = tag; (p = strstr(p, name)); p += l) {
        const char *q = p + l; q += strspn(q, " \t\r\n");
        if (p == tag || !isspace((unsigned char)p[-1]) || *q != '=') continue;
        q++; q += strspn(q, " \t\r\n");
        const char *e = *q == '"' || *q == '\'' ? strchr(q + 1, *q) : NULL;
        if (e && (size_t)(e - q - 1) < cap) { memcpy(out, q + 1, (size_t)(e - q - 1)); out[e - q - 1] = 0; plain(out); }
        return;
    }
}
/* What came first belongs after E, the newest that came: so it is nearly always.  A serial may come in its own order, and then often has no dates */
static int backwards(const struct feed *f, const struct tune *e)
{
    if (!f->serial) return 1;
    return f->first.date && f->first.date != e->date ? f->first.date > e->date : f->first.number && f->number ? f->first.number > f->number : f->first.date > 0;
}
/* an episode is whole.  Nonzero: no more of the feed is needed */
static int item(struct feed *f)
{
    struct tune *e = &f->e; const char *q = strcspn(e->url, "?") > 4 ? e->url + strcspn(e->url, "?") - 4 : "";
    if (!e->url[0]) return 0;
    if (strncasecmp(f->type, "audio/mp", 8) || !strncasecmp(f->type, "audio/mp4", 9)) if (strncasecmp(q, ".mp3", 4) && !(!strncasecmp(f->type, "audio/aac", 9) && aac_stream_usable())) { f->unplayable++; return 0; }
    if (strncmp(e->url, "http://", 7) && strncmp(e->url, "https://", 8)) return 0;
    id_of(f->guid[0] ? f->guid : e->url, e->id);
    if (!e->name[0]) snprintf(e->name, sizeof e->name, "an episode without a title");
    if (!e->date && f->n) e->date = f->list[f->n - 1].date;
    if (!f->n) f->first.date = e->date, f->first.number = f->number;
    if (f->n == TUNES_MAX) { memmove(f->list, f->list + 1, sizeof *f->list * (TUNES_MAX - 1)); f->n--; if (f->found) f->found--; }
    f->list[f->n++] = *e;
    if (f->seek && !strcmp(f->seek, e->id)) f->found = f->n;
    f->back = backwards(f, e);
    if (f->seek) return f->found && f->n - f->found >= TUNES_MAX / 2;
    return f->n == TUNES_MAX && (f->serial ? !f->back : f->list[0].date >= e->date);        /* (a serial is wanted from its beginning) */
}
static int tag(struct feed *f)
{
    f->tag[f->ntag] = 0; const char *t = f->tag; int end = *t == '/'; size_t l = strcspn(t + end, " \t\r\n/");
#define IS(name) (l == sizeof name - 1 && !memcmp(t + end, name, l))
    if (IS("item")) {
        if (end && f->item) { f->item = 0; return item(f); }
        f->item = !end; memset(&f->e, 0, sizeof f->e); f->guid[0] = f->type[0] = 0; f->number = f->wanted = 0;
        return 0;
    }
    int ours = f->item ? IS("title") || IS("guid") || IS("pubDate") || IS("itunes:duration") || IS("itunes:episode") : IS("itunes:type");
    if (f->item && IS("enclosure") && !end && !f->e.url[0]) { attribute(t, "url", f->e.url, sizeof f->e.url); attribute(t, "type", f->type, sizeof f->type); }
    if (!ours) return 0;
    if (!end) { f->wanted = 1; f->ntext = 0; return 0; }
    if (!f->wanted) return 0;
    f->text[f->ntext] = 0; f->wanted = 0; plain(f->text);
    if (!f->item) f->serial = !strcasecmp(f->text, "serial"); else if (IS("itunes:episode")) f->number = secs_of(f->text); else if (IS("title")) { if (!f->e.name[0]) fit(f->e.name, sizeof f->e.name, f->text); } else if (IS("guid")) fit(f->guid, sizeof f->guid, f->text); else if (IS("pubDate")) f->e.date = date_of(f->text); else f->e.secs = secs_of(f->text);
#undef IS
    return 0;
}
static void letter(struct feed *f, char c) { if (f->wanted && f->ntext + 1 < sizeof f->text) f->text[f->ntext++] = c; }
static int feed_data(void *arg, const void *d, size_t n)
{
    struct feed *f = arg;
    for (const char *p = d, *end = p + n; p < end; p++) switch (f->in) {
        case TEXT: if (*p == '<') { f->in = TAG; f->ntag = 0; f->quote = 0; } else letter(f, *p); break;
        case TAG:
            if (f->quote) { if (*p == f->quote) f->quote = 0; }
            else if ((*p == '"' || *p == '\'') && f->tag[0] != '!' && f->ntag) f->quote = *p;
            else if (*p == '>') { f->in = TEXT; if (tag(f)) return 1; break; }
            if (f->ntag + 1 < sizeof f->tag) f->tag[f->ntag++] = *p;
            if (f->ntag == 3 && !memcmp(f->tag, "!--", 3)) f->in = REMARK, f->run = 0;
            if (f->ntag == 8 && !memcmp(f->tag, "![CDATA[", 8)) f->in = CDATA, f->run = 0;
            break;
        case REMARK: if (*p == '>' && f->run >= 2) f->in = TEXT; f->run = *p == '-' ? f->run + 1 : 0; break;
        case CDATA:
            if (*p == ']') { f->run++; break; }
            if (*p == '>' && f->run >= 2) { f->in = TEXT; f->run -= 2; }
            for (; f->run > 0; f->run--) letter(f, ']');
            f->run = 0; if (f->in == CDATA) letter(f, *p);
    }
    return 0;
}
static int on_head(void *arg, int status, long long length) { (void)arg; (void)length; return status != 200; }
static const char *test_directory(const struct directory *d) { const char *e = getenv(d->test); return e && *e ? e : NULL; }

/* The feed at URL into F, the oldest first: the newest episodes, of a serial the first, or those around SEEK.  0, or why not */
static const char *feed_read(struct feed *f, const char *url, const char *seek, const struct limit *l)
{
    char err[200] = "";
    memset(f, 0, sizeof *f); f->seek = seek;
    struct http r = { .url = url, .agent = "hassmic", .redirects = 10, .verify = 1, .away = !test_directory(directories), .connect_s = 6, .total_s = limit_s(limit_end(l, 20000)), .stop = l ? l->stop : NULL, .head = on_head, .data = feed_data, .arg = f };
    int rc = http_run(&r, err, sizeof err);
    /* (cut off by the time: what came of it is enough, unless it was to go to its end) */
    if (r.status != 200 || (rc == HTTP_FAILED && (!f->n || !f->seek || !f->found))) { if (r.status && r.status != 200) snprintf(err, sizeof err, "HTTP %d", r.status); fprintf(stderr, "radio: a podcast's feed cannot be read\n"); return "the podcast's list of episodes cannot be reached"; }
    f->cut = rc == HTTP_FAILED;
    if (f->seek && !f->found) f->n = 0;
    else if (!f->n) return f->unplayable ? "its episodes are of a kind this speaker cannot play" : "it has no episodes";
    struct tune *all = f->list; int k = 0;
    for (int i = 0; f->back && i < f->n / 2; i++) { struct tune x = all[i]; all[i] = all[f->n - 1 - i]; all[f->n - 1 - i] = x; }
    for (int i = 1; i < f->n; i++) { struct tune x = all[i]; for (k = i; k && all[k - 1].date > x.date; k--) all[k] = all[k - 1]; all[k] = x; }     /* (those of one date stay as they are) */
    return NULL;
}

/* ---------------------------------------------------------------- finding a show */

static int collect(void *arg, const void *d, size_t n) { struct buf *b = arg; if (b->n + n > 1 << 20) return 1; put(b, d, n); return b->bad; }

#define EXACT 200                           /* a score for the whole name, with nothing said beyond it but the maker's */
/* how well NAME by BY is what was said, 0: not at all.  The name to the letter counts most: "Serial" is not "Serial Killers" */
static int score(const struct said *w, const char *name, const char *by, const char *const *fillers)
{
    char n[160], nt[160], m[160], mt[160], q[120], one[160], *s_; int in_name = 0, all = 0, whole = 1;
    fold(name, n, sizeof n); snprintf(nt, sizeof nt, "%s", n); squeeze(nt); fold(by, m, sizeof m); snprintf(mt, sizeof mt, "%s", m); squeeze(mt);
    for (int i = 0; i < w->n; i++) { int a = has_word(n, nt, w->word[i]); in_name += a; all += a || has_word(m, mt, w->word[i]); }
    if (!in_name || all * 2 < w->n) return 0;
    snprintf(q, sizeof q, " %s ", w->q); snprintf(one, sizeof one, "%s", n);
    for (char *p = strtok_r(one, " ", &s_); p && whole; p = strtok_r(NULL, " ", &s_)) { char x[170]; snprintf(x, sizeof x, " %s ", p); whole = filler(p, fillers) || strstr(q, x); }
    return 60 * all / w->n + 30 * in_name / w->n + (whole ? all == w->n ? EXACT : 40 : 0);
}
#define HITS_MAX 6
struct hits { struct show s[HITS_MAX]; char language[HITS_MAX][24], want[24]; int score[HITS_MAX], n; };      /* the best first, of equally good ones those in the language wanted (want, as the directory names it: "German"; "" any) */
static int wanted(const struct hits *h, const char *language) { return h->want[0] && !strcasecmp(language, h->want); }
/* who made it: their name, or the first of several, a first and a last name each */
static void maker(const struct json *j, int t, char *out, size_t cap)
{
    char a[60], z[60]; out[0] = 0;
    if (t < 0 || json_type(j, t) != J_ARR) { json_str(j, t, out, cap); return; }
    JSON_EACH(j, t, k) { json_str(j, json_get(j, k, "first_name"), a, sizeof a); json_str(j, json_get(j, k, "last_name"), z, sizeof z); snprintf(out, cap, "%s %s", a, z); return; }
}
/* One question to the directory D, its answer among the hits (equally good ones in its own order, those in the language wanted before the others).  -1: no answer */
static int ask(const struct directory *d, const char *words, const struct said *w, struct hits *h, const struct limit *l)
{
    struct buf u = { 0 }, o = { 0 }; struct json j = { 0 }; char err[200] = ""; const char *test = test_directory(d); int rc = -1;
    puts_(&u, test ? test : d->ask); url_word(&u, words);
    struct http r = { .url = u.p, .agent = "hassmic", .redirects = 2, .redirect_https = !test, .verify = 1, .connect_s = 5, .total_s = limit_s(limit_end(l, 8000)), .stop = l->stop, .data = collect, .arg = &o };
    int failed = u.bad || http_run(&r, err, sizeof err);
    if (!failed && d->begins && r.status == 404) rc = 0;
    else if (failed || r.status != 200 || !o.p || json_parse(&j, o.p, o.n)) fprintf(stderr, "radio: the directory of %ss cannot be reached: %s (HTTP %d)\n", d->kind, err, r.status);
    else {
        rc = 0;
        JSON_EACH(&j, json_get(&j, 0, d->shows), k) {
            struct show x = { .of = (int)(d - directories) }; char in[24] = ""; int f = json_get(&j, k, d->feed);
            if (f < 0 || j.t[f].end - j.t[f].start >= (int)sizeof x.feed) continue;
            json_str(&j, json_get(&j, k, d->name), x.name, sizeof x.name); maker(&j, json_get(&j, k, d->by), x.by, sizeof x.by); json_str(&j, f, x.feed, sizeof x.feed);
            if (d->language) json_str(&j, json_get(&j, k, d->language), in, sizeof in);
            plain(x.name); plain(x.by); plain(in);
            int is = !x.name[0] || (strncmp(x.feed, "http://", 7) && strncmp(x.feed, "https://", 8)) ? 0 : score(w, x.name, x.by, d->fillers);
            int at = 0; while (at < h->n && (h->score[at] > is || (h->score[at] == is && wanted(h, h->language[at]) >= wanted(h, in))) && strcmp(h->s[at].feed, x.feed)) at++;
            if (!is || at == HITS_MAX || (at < h->n && !strcmp(h->s[at].feed, x.feed))) continue;
            if (h->n < HITS_MAX) h->n++;
            for (int i = h->n - 1; i > at; i--) h->s[i] = h->s[i - 1], h->score[i] = h->score[i - 1], memcpy(h->language[i], h->language[i - 1], sizeof *h->language);
            h->s[at] = x; h->score[at] = is; memcpy(h->language[at], in, sizeof in);
        }
    }
    json_free(&j); buf_free(&u); buf_free(&o);
    return rc;
}
static int time_left(const struct limit *l) { return !limit_stopped(l) && l->end - limit_now() > 500; }
/* What begins with WORDS: without the article, and with fewer and fewer of them ("Treasure Island Stevenson"); then so with the article.  -1: no answer */
static int find_begun(const struct directory *d, const char *words, const struct said *w, struct hits *h, const struct limit *l)
{
    char t[100], first[12]; const char *from = words + strspn(words, " "), *rest = strchr(from, ' '); int asked = 0;
    snprintf(first, sizeof first, "%.*s", (int)strcspn(from, " "), from); for (char *c = first; *c; c++) *c = (char)tolower((unsigned char)*c);
    for (int with = !rest || !filler(first, articles); with < 2; with++) {
        fit(t, sizeof t, with ? from : rest + strspn(rest, " "));
        for (char *z; *t && asked < 10 && time_left(l); *z = 0) {
            asked++; if (ask(d, t, w, h, l) < 0) return -1;
            if (h->n) return 0;
            if (!(z = strrchr(t, ' '))) break;
            while (z > t && strchr(" ,;:-", z[-1])) z--;
        }
    }
    return 0;
}
/* The shows WORDS mean: how many, -1 the directory D cannot be asked */
static int find(const struct directory *d, const char *words, struct hits *h, const struct limit *question)
{
    const char *const *fillers = d->fillers; struct said w; struct limit l = { question ? question->stop : NULL, limit_end(question, 12000) };
    h->n = 0;
    said_of(&w, words, fillers);
    if (!w.n) return 0;
    pthread_mutex_lock(&P.lock);            /* one that was heard, by its whole name; in which language, nobody knows any more */
    for (int i = 0; i < P.n && !h->n && !h->want[0]; i++) if (&directories[P.h[i].s.of] == d && score(&w, P.h[i].s.name, P.h[i].s.by, fillers) >= EXACT) { h->n = 1; h->score[0] = EXACT; h->s[0] = P.h[i].s; h->language[0][0] = 0; }
    pthread_mutex_unlock(&P.lock);
    if (h->n) return 1;
    if (d->begins) return find_begun(d, words, &w, h, &l) < 0 ? -1 : h->n;
    /* It wants every word somewhere in the name or the maker's: then without those that only say what it is ("the podcast by"), and
     * without each one in turn ("99 percent invisible" is found by "99 invisible" only) */
    int bad = ask(d, words, &w, h, &l) < 0; char q[100] = "";
    for (int i = 0; i < w.n; i++) { size_t k = strlen(q); snprintf(q + k, sizeof q - k, "%s%s", k ? " " : "", w.word[i]); }
    if (!h->n && !bad && strcmp(q, w.q)) bad = ask(d, q, &w, h, &l) < 0;
    int n = 1; for (char *c = q; *c; c++) n += *c == ' ';
    for (int out = h->n ? -1 : n - 1; (!h->n || h->score[0] < EXACT) && !bad && n > 1 && n <= 6 && out >= 0 && time_left(&l); out--) {
        char t[100], *o = t; const char *p = q; struct said v;
        for (int i = 0; i < n; i++) { size_t k = strcspn(p, " "); if (i != out) { if (o > t) *o++ = ' '; memcpy(o, p, k); o += k; } p += k + (p[k] == ' '); }
        *o = 0; said_of(&v, t, fillers);
        if (!v.n || (strlen(t) < 4 && n > 2)) continue;
        bad = ask(d, t, &w, h, &l) < 0;
    }
    return h->n ? h->n : bad ? -1 : 0;
}

/* ---------------------------------------------------------------- where somebody stopped, kept */

static void *save(void *arg)                /* a thread of its own: the flash takes its time */
{
    struct buf b = { 0 }; char p[300]; (void)arg;
    pthread_mutex_lock(&save_lock); pthread_mutex_lock(&P.lock);
    puts_(&b, "[");
    for (int i = 0; i < P.n; i++) {
        const struct heard *h = &P.h[i]; const struct tune *t = &h->t;
        puts_(&b, i ? ",\n{\"show\":" : "\n{\"show\":"); put_json(&b, h->s.name); puts_(&b, ",\"by\":"); put_json(&b, h->s.by); puts_(&b, ",\"feed\":"); put_json(&b, h->s.feed); putf(&b, ",\"kind\":\"%s\",\"serial\":%s", directories[h->s.of].kind, h->s.serial ? "true" : "false");
        puts_(&b, ",\"id\":"); put_json(&b, t->id); puts_(&b, ",\"episode\":"); put_json(&b, t->name); puts_(&b, ",\"url\":"); put_json(&b, t->url);
        putf(&b, ",\"date\":%lld,\"secs\":%d,\"byte\":%lld,\"ms\":%lld,\"rate\":%d,\"size\":%lld,\"ended\":%s}", t->date, t->secs, t->at.byte, t->at.ms, t->at.rate, t->at.size, h->ended ? "true" : "false");
    }
    puts_(&b, "]\n");
    pthread_mutex_unlock(&P.lock);
    state_path(p, sizeof p, "direct-podcasts.json");
    if (b.bad || statefile_write(p, 0600, b.p, b.n)) fprintf(stderr, "radio: the podcasts' places are not saved: %s\n", strerror(errno));
    pthread_mutex_unlock(&save_lock);
    buf_free(&b);
    return NULL;
}
static void save_soon(void) { pthread_t t; if (!pthread_create(&t, NULL, save, NULL)) pthread_detach(t); }
static void load(void)
{
    char p[300], *t = malloc(1 << 17); struct json j = { 0 }; FILE *f; size_t n = 0;
    state_path(p, sizeof p, "direct-podcasts.json");
    if (t && (f = fopen(p, "r"))) { n = fread(t, 1, 1 << 17, f); fclose(f); }
    if (n && !json_parse(&j, t, n)) JSON_EACH(&j, 0, k) {
        struct heard *h = &P.h[P.n]; struct tune *e = &h->t; char kind[12];
        if (P.n == SHOWS_MAX) break;
        memset(h, 0, sizeof *h);
        json_str(&j, json_get(&j, k, "show"), h->s.name, sizeof h->s.name); json_str(&j, json_get(&j, k, "by"), h->s.by, sizeof h->s.by); json_str(&j, json_get(&j, k, "feed"), h->s.feed, sizeof h->s.feed);
        json_str(&j, json_get(&j, k, "id"), e->id, sizeof e->id); json_str(&j, json_get(&j, k, "episode"), e->name, sizeof e->name); json_str(&j, json_get(&j, k, "url"), e->url, sizeof e->url);
        e->date = json_int(&j, json_get(&j, k, "date"), 0); e->secs = (int)json_int(&j, json_get(&j, k, "secs"), 0); h->ended = json_bool(&j, json_get(&j, k, "ended"), 0);
        e->at.byte = json_int(&j, json_get(&j, k, "byte"), 0); e->at.ms = json_int(&j, json_get(&j, k, "ms"), 0); e->at.rate = (int)json_int(&j, json_get(&j, k, "rate"), 0); e->at.size = json_int(&j, json_get(&j, k, "size"), 0);
        json_str(&j, json_get(&j, k, "kind"), kind, sizeof kind); h->s.of = directory_of(kind); if (h->s.of < 0) h->s.of = 0; h->s.serial = json_bool(&j, json_get(&j, k, "serial"), 0);      /* (until December 2026 there were podcasts only) */
        memcpy(e->by, h->s.name, sizeof e->by);
        if (h->s.name[0] && h->s.feed[0] && e->id[0] && e->url[0] && e->at.byte >= 0 && e->at.ms >= 0) P.n++;
    }
    json_free(&j); free(t);
}
static void go_with(struct feed *f, const struct show *s) { for (int i = 0; i < f->n; i++) { snprintf(f->list[i].by, sizeof f->list[i].by, "%s", s->name); f->list[i].goes_on = s->serial; } }
static const struct tune_source source;
/* The player is at the last of a serial that it has: those after it.  A thread of its own, long before they are wanted */
struct after { struct show s; char id[40]; };
static void *read_on(void *arg)
{
    struct after *a = arg; struct feed *f = malloc(sizeof *f); int read = f && !feed_read(f, a->s.feed, a->id, NULL) && !f->cut, more = 0;
    if (read && f->n && strcmp(f->list[f->n - 1].id, a->id)) { go_with(f, &a->s); more = 1; read = player_more(&source, f->list, f->n, a->id); }
    pthread_mutex_lock(&P.lock);
    if (read && !strcmp(P.last, a->id)) snprintf(P.last, sizeof P.last, "%s", more ? f->list[f->n - 1].id : "");       /* (else it is tried again in a minute) */
    P.reads = 0;
    pthread_mutex_unlock(&P.lock);
    free(f); free(a);
    return NULL;
}
static void read_on_after(const struct tune *t)
{
    pthread_t th; struct after *a = NULL;
    pthread_mutex_lock(&P.lock);
    if (P.last[0] && !strcmp(P.last, t->id) && !strcmp(P.now.name, t->by) && !P.reads && (a = malloc(sizeof *a))) { a->s = P.now; memcpy(a->id, P.last, sizeof a->id); P.reads = 1; }
    pthread_mutex_unlock(&P.lock);
    if (!a) return;
    if (!pthread_create(&th, NULL, read_on, a)) { pthread_detach(th); return; }
    pthread_mutex_lock(&P.lock); P.reads = 0; pthread_mutex_unlock(&P.lock); free(a);
}
static void began(const struct tune *t)     /* its show comes first */
{
    pthread_mutex_lock(&P.lock);
    if (strcmp(t->by, P.now.name)) { pthread_mutex_unlock(&P.lock); return; }       /* (another one was asked for meanwhile) */
    int i = 0; while (i < P.n && strcmp(P.h[i].s.feed, P.now.feed)) i++;
    if (i == P.n) { if (P.n < SHOWS_MAX) P.n++; else i--; }
    memmove(P.h + 1, P.h, sizeof *P.h * (size_t)i);
    P.h[0].s = P.now; P.h[0].t = *t; P.h[0].ended = 0;
    pthread_mutex_unlock(&P.lock);
    save_soon(); read_on_after(t);
}
static void left(const struct tune *t, int ended)
{
    pthread_mutex_lock(&P.lock);
    for (int i = 0; i < P.n; i++) if (!strcmp(P.h[i].t.id, t->id) && !strcmp(P.h[i].t.by, t->by)) { P.h[i].t = *t; P.h[i].ended = ended; }
    pthread_mutex_unlock(&P.lock);
    save_soon(); if (!ended) read_on_after(t);
}
static const struct tune_source source = { .began = began, .left = left };
int podcast_on(const struct player_now *n) { return n->has && n->of == &source; }
void podcast_begin(void) { load(); }

/* ---------------------------------------------------------------- the AIs' tool */

static void no(struct buf *b, const char *why) { puts_(b, "{\"error\":"); put_json(b, why); puts_(b, "}"); }
static void clock_of(struct buf *b, long long s) { if (s >= 3600) putf(b, "\"%lld:%02lld:%02lld\"", s / 3600, s / 60 % 60, s % 60); else putf(b, "\"%lld:%02lld\"", s / 60, s % 60); }
/* what plays now, once it does.  FOUND: number AT of these, NULL: it was not searched for */
static void told(struct buf *b, const struct hits *found, int at, const struct limit *l)
{
    struct tune t; char why[160] = "", s[320]; int r;
    memset(&t, 0, sizeof t); r = player_settled(12000, l, &t, why, sizeof why);
    if (r < 0) { snprintf(s, sizeof s, "the episode %.120s does not play: %s", t.name, why); no(b, s); return; }
    pthread_mutex_lock(&P.lock); char by[120]; snprintf(by, sizeof by, "%s", P.now.by); const struct directory *d = &directories[P.now.of]; pthread_mutex_unlock(&P.lock);
    putf(b, "{\"%s\":", d->kind); put_json(b, t.by); puts_(b, ",\"episode\":"); put_json(b, t.name);
    puts_(b, ",\"by\":"); put_json(b, by);
    if (t.date) { struct tm tm; local_time((time_t)t.date, &tm); strftime(s, sizeof s, ",\"date\":\"%A %Y-%m-%d %H:%M\"", &tm); puts_(b, s); }
    if (t.at.ms >= 1000) { puts_(b, ",\"goes_on_at\":"); clock_of(b, t.at.ms / 1000); }
    if (t.secs) { puts_(b, ",\"length\":"); clock_of(b, t.secs); }
    if (duck_sleep_left()) putf(b, ",\"stops_in_minutes\":%d", (duck_sleep_left() + 59) / 60);
    if (found && found->score[at] < EXACT) putf(b, ",\"note\":\"no %s is called exactly that: if this is another one, search again with who %s it\"", d->kind, d->begins ? "wrote" : "makes");
    if (found && found->language[at][0]) {          /* other readings of it, other languages */
        puts_(b, ",\"language\":"); put_json(b, found->language[at]);
        for (int i = 0, n = 0; i < found->n; i++) if (i != at) { puts_(b, n++ ? "," : ",\"also_found\":["); puts_(b, "{\"search\":"); put_json(b, found->s[i].name); puts_(b, ",\"language\":"); put_json(b, found->language[i]); puts_(b, "}"); }
        if (found->n > 1) puts_(b, "]");
    }
    puts_(b, r ? ",\"playing\":true}" : ",\"playing\":\"it still connects\"}");
}
static void start(const struct show *s, struct feed *f, int at)
{
    go_with(f, s);
    pthread_mutex_lock(&P.lock);
    P.now = *s; snprintf(P.last, sizeof P.last, "%s", s->serial ? f->list[f->n - 1].id : "");
                                            /* where the show stopped in it, it goes on */
    for (int i = 0; i < P.n; i++) if (!strcmp(P.h[i].s.feed, s->feed) && !strcmp(P.h[i].t.id, f->list[at].id) && !P.h[i].ended) f->list[at].at = P.h[i].t.at;
    pthread_mutex_unlock(&P.lock);
    player_start(&source, f->list, f->n, at);
}
static const char over[] = "that was its last episode; play begins it again";
/* episode ID of S, or BY so many newer or older than it.  0, or why not */
static const char *open_at(struct feed *f, const struct show *s, const char *id, int by, const struct limit *l)
{
    const char *why = feed_read(f, s->feed, id, l); int i = 0;
    if (why) return why;
    while (i < f->n && strcmp(f->list[i].id, id)) i++;
    if (i == f->n) return "that episode is no longer in the podcast's list";
    if (i + by < 0) return s->serial ? "this is its first episode" : "there is no older episode";
    if (i + by >= f->n) return s->serial ? over : "that was the newest episode: there is no newer one yet";
    start(s, f, i + by);
    return NULL;
}
/* H where it stopped, or what comes after it when it had ended.  0, or why not */
static const char *go_on(struct feed *f, const struct heard *h, const struct player_now *now, const struct limit *l)
{
    if (podcast_on(now) && !h->ended && !strcmp(now->tune.id, h->t.id) && (now->on || player_go())) return NULL;
    const char *why = open_at(f, &h->s, h->t.id, h->ended, l);
    if (!why || h->ended) return why;
    f->n = 1; f->list[0] = h->t; start(&h->s, f, 0);        /* (its list is gone or cannot be reached: the file by itself) */
    return NULL;
}
/* The newest episode of S, a serial where it stopped, or FRESH from its first.  0, or why not */
static const char *begin(struct feed *f, struct show *s, int fresh, const struct player_now *now, const struct limit *l)
{
    struct heard h; const char *why; int known = 0;
    pthread_mutex_lock(&P.lock);
    for (int i = 0; i < P.n && !known; i++) if (!strcmp(P.h[i].s.feed, s->feed) && P.h[i].s.serial) { known = 1; if (fresh) memset(&P.h[i].t.at, 0, sizeof P.h[i].t.at); h = P.h[i]; }
    pthread_mutex_unlock(&P.lock);
    if (known && !fresh && (why = go_on(f, &h, now, l)) != over) return why;
    if ((why = feed_read(f, s->feed, NULL, l))) return why;
    s->serial = f->serial; start(s, f, s->serial ? 0 : f->n - 1);
    return NULL;
}
/* Which of those heard WORDS mean, the last one first and only those of directory OF (-1: all); words that say no name mean the last one.  P.lock held; P.n: none */
static int heard_as(const char *words, int of)
{
    for (int any = 0; any < 2; any++) for (int i = 0; i < P.n; i++) {
        const char *const *fillers = directories[P.h[i].s.of].fillers; struct said w; int named = 0;
        if (of >= 0 && P.h[i].s.of != of) continue;
        said_of(&w, words, fillers); for (int k = 0; k < w.n; k++) named |= !filler(w.word[k], fillers);
        if (any ? !named : w.n && score(&w, P.h[i].s.name, P.h[i].s.by, fillers) >= 60) return i;
    }
    return P.n;
}
void podcast_do(const char *what, const char *kind, const char *words, const char *language, int secs, const struct limit *l, struct buf *b)
{
    struct player_now now; struct show s; struct heard h; struct hits all; const char *why = NULL; char t[120]; int r, at = 0, of = directory_of(kind), searched = 0;
    player_now(&now);
    if (!strcmp(what, "seek")) {
        if (!podcast_on(&now) || now.state == PLAYER_OFF) no(b, "no podcast plays, and a radio station is live");
        else if (!player_seek(secs)) no(b, "the episode is not that long");
        else { player_go(); told(b, NULL, 0, l); }
        return;
    }
    struct feed *f = malloc(sizeof *f);
    if (!f) { no(b, "out of memory"); return; }
    if (!strcmp(what, "play")) {
        const struct directory *d = &directories[of < 0 ? 0 : of]; const int fresh = secs <= -99999;
        snprintf(all.want, sizeof all.want, "%s", d->language ? language : ""); plain(all.want);
        r = find(d, words, &all, l);
        if (limit_stopped(l)) why = "it was stopped";
        else if (r < 0) { snprintf(t, sizeof t, "the directory of %ss cannot be reached", d->kind); why = t; }
        else if (!r) why = d->none;
        else {
            /* some have a twin with pictures, which no speaker plays: then the maker's other one */
            const char *first = why = begin(f, &all.s[0], fresh, &now, l);
            while (why && f->unplayable && ++at < r && !strcmp(all.s[at].by, all.s[0].by)) why = begin(f, &all.s[at], fresh, &now, l);
            if (why) why = first; else searched = 1;
        }
    } else if (!strcmp(what, "resume")) {
        pthread_mutex_lock(&P.lock);
        at = heard_as(words, of); int ok = at < P.n; if (ok) h = P.h[at];
        pthread_mutex_unlock(&P.lock);
        if (ok) why = go_on(f, &h, &now, l);
        else { snprintf(t, sizeof t, words[0] ? "that %s was not heard here yet: play it" : "no %s was heard here yet", of < 0 ? "podcast" : directories[of].kind); why = t; }
    } else if (!podcast_on(&now)) why = "no podcast plays";
    else if (!player_skip(*what == 'n' ? 1 : -1)) {         /* the end of what was read of the list */
        pthread_mutex_lock(&P.lock); s = P.now; pthread_mutex_unlock(&P.lock);
        why = open_at(f, &s, now.tune.id, *what == 'n' ? 1 : -1, l);
    }
    if (why) no(b, why); else told(b, searched ? &all : NULL, at, l);
    free(f);
}
