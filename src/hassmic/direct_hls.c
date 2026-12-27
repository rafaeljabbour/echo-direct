/* Stations that send HLS (RFC 8216), as the BBC does: a list names short files of sound, a new one every few seconds, and is asked for
 * again and again.  Here they become what a plain stream is, one run of AAC or MP3 frames; the player knows no difference.
 *
 * A list may name other lists first, one for each bitrate.  A file is the frames themselves behind a tag, or MPEG-TS: packets of
 * 188 bytes, of which those of the sound are taken out of their wrapping.  Not encrypted ones, MP4, or a program with pictures: of the 139
 * such stations among the 1,000 most played, 2 send MP4 and 14 pictures (2026-12-27).  Where one piece of a program ends and another
 * begins (EXT-X-DISCONTINUITY) needs nothing: every frame says itself what it is.
 *
 * All of it is a stranger's: a list is read line by line as it comes (one had 4,575 files in it), a file goes through in
 * packets, and what is kept has a fixed size.  An address in a list is fetched under the same rule as the station's own (away). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "direct_hls.h"
#include "direct_limit.h"
#include "http.h"

#define BEGIN_WITH 3                        /* files from the newest back, to begin with: what the RFC asks for, and what bridges a hiccup */
#define FILES_MAX 8                         /* addresses kept from one list; what comes after them is asked for again */
#define LIST_BYTES (2 << 20)
#define FILE_BYTES (16 << 20)               /* ten seconds of sound are less than half of one */
#define KBPS_MAX 260                        /* the best sound up to this: as the search has it (direct_radio.c), and what the wrapping adds */
#define LOST_MAX 3                          /* files or lists missed one after the other */

/* ---------------------------------------------------------------- a list */

struct list {
    char line[HTTP_URL_MAX], url[HTTP_URL_MAX], from[HTTP_URL_MAX]; size_t n, bytes; int cut, lines, bad;       /* the line under way; FROM: where the list is */
    /* of files */
    long long want, seq; int target, ms, ended, more;       /* WANT: the first one wanted, -1 the newest; SEQ: the next line's number; MS: how long the last one is; MORE: there was no room for all */
    struct { long long at; char *url; } file[FILES_MAX]; int files;
    const char *odd;                                        /* why the files from here on cannot be played */
    const char *why;                                        /* ... and one of them is wanted */
    /* of lists */
    int lists, here; long kbps, best_kbps; char *best;      /* HERE: the next address is a list for KBPS, -1: one that is no use */
};

static void list_drop(struct list *l) { while (l->files) free(l->file[--l->files].url); free(l->best); l->best = NULL; }
static void list_begin(struct list *l, long long want)
{
    list_drop(l); l->n = l->bytes = 0; l->cut = l->lines = l->bad = 0;
    l->want = want; l->seq = 0; l->target = 10; l->ms = 0; l->ended = l->more = 0; l->odd = l->why = NULL;
    l->lists = l->here = 0; l->kbps = l->best_kbps = 0;
}
/* the value of NAME in a tag's NAME=value,NAME="value",... into OUT; 0: it has none */
static int attribute(const char *p, const char *name, char *out, size_t cap)
{
    const size_t l = strlen(name);
    while (*p) {
        const char *eq = p + strcspn(p, "=,"), *v, *e;
        if (*eq != '=') { p = eq + (*eq == ','); continue; }
        v = eq + 1;
        if (*v == '"') { v++; e = v + strcspn(v, "\""); } else e = v + strcspn(v, ",");
        while (*p == ' ') p++;
        if ((size_t)(eq - p) == l && !memcmp(p, name, l)) { snprintf(out, cap, "%.*s", (int)(e - v), v); return 1; }
        p = e + (*e == '"'); p += strcspn(p, ","); p += *p == ',';
    }
    return 0;
}
static int better(long a, long b) { return a <= KBPS_MAX ? b > KBPS_MAX || a > b : a < b; }        /* of two bitrates */
static void address(struct list *l)
{
    if (l->here) {
        const int use = l->here > 0; l->here = 0;
        if (!use || l->cut || (l->best && !better(l->kbps, l->best_kbps)) || http_join(l->from, l->line, l->url, sizeof l->url)) return;
        free(l->best); l->best = strdup(l->url); l->best_kbps = l->kbps;
        return;
    }
    if (l->lists) return;
    const long long at = l->seq++;
    if (at < l->want) return;
    if (l->odd) { l->why = l->odd; return; }
    if (l->want >= 0 && l->files == FILES_MAX) { l->more = 1; return; }
    if (l->want < 0 && l->files == BEGIN_WITH) { free(l->file[0].url); memmove(l->file, l->file + 1, sizeof *l->file * (size_t)--l->files); }
    if (l->cut || http_join(l->from, l->line, l->url, sizeof l->url)) return;           /* (as one that is lost) */
    if ((l->file[l->files].url = strdup(l->url))) l->file[l->files++].at = at;
}
static const char *tag(const struct list *l, const char *name) { const size_t n = strlen(name); return strncmp(l->line, name, n) ? NULL : l->line + n; }
static void line(struct list *l)
{
    char v[200]; const char *t; size_t n = l->n;
    while (n && (l->line[n - 1] == '\r' || l->line[n - 1] == ' ' || l->line[n - 1] == '\t')) n--;
    l->line[n] = 0; l->n = 0;
    if (!l->line[0]) { l->cut = 0; return; }
    if (!l->lines++) { l->bad = !strstr(l->line, "#EXTM3U"); return; }
    if (l->line[0] != '#') address(l);
    else if ((t = tag(l, "#EXT-X-STREAM-INF:"))) {
        l->lists = 1; l->here = 1;
        l->kbps = attribute(t, "BANDWIDTH", v, sizeof v) ? strtol(v, NULL, 10) / 1000 : 0; if (l->kbps < 0) l->kbps = 0;
        if (attribute(t, "RESOLUTION", v, sizeof v) || (attribute(t, "CODECS", v, sizeof v) && (!strstr(v, "mp4a") || strstr(v, "avc") || strstr(v, "hvc") || strstr(v, "hev") || strstr(v, "vp0")))) l->here = -1;
    } else if ((t = tag(l, "#EXT-X-MEDIA-SEQUENCE:"))) { const long long s = strtoll(t, NULL, 10); if (!l->seq && s > 0 && s < 1LL << 60) l->seq = s; }
    else if ((t = tag(l, "#EXT-X-TARGETDURATION:"))) { const long s = strtol(t, NULL, 10); l->target = s < 1 ? 1 : s > 60 ? 60 : (int)s; }
    else if ((t = tag(l, "#EXTINF:"))) { const double s = strtod(t, NULL); l->ms = s >= 0.2 && s <= 60 ? (int)(s * 1000) : 0; }
    else if ((t = tag(l, "#EXT-X-KEY:"))) l->odd = attribute(t, "METHOD", v, sizeof v) && !strcmp(v, "NONE") ? NULL : "its sound is encrypted";
    else if (tag(l, "#EXT-X-MAP:") || tag(l, "#EXT-X-BYTERANGE:")) l->odd = "it sends a kind of file the Echo cannot play";
    else if (tag(l, "#EXT-X-ENDLIST")) l->ended = 1;
    l->cut = 0;
}
static int list_feed(void *arg, const void *d, size_t n)
{
    struct list *l = arg; const char *p = d;
    if ((l->bytes += n) > LIST_BYTES) { l->bad = 1; return 1; }
    while (n) {
        const char *e = memchr(p, '\n', n); const size_t k = e ? (size_t)(e - p) : n, room = sizeof l->line - 1 - l->n;
        memcpy(l->line + l->n, p, k < room ? k : room); l->n += k < room ? k : room; if (k > room) l->cut = 1;
        if (!e) break;
        p = e + 1; n -= k + 1; line(l);
        if (l->bad) return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- a file */

struct file {
    enum { NEW, PLAIN, TS } kind; uint8_t p[188]; size_t n, bytes, skip;    /* P: a packet, or how the file begins; SKIP: of a tag, or of what is before the sound in its packets */
    int pmt, pid, begun, heard;                             /* the packets that say which are the sound's, and those (-1: not known yet); BEGUN: the sound's first beginning was seen; HEARD: some of it was handed on */
    const char *why; int over;
    const struct hls_to *to;
};
static void file_begin(struct file *f, const struct hls_to *to) { f->kind = NEW; f->n = f->bytes = f->skip = 0; f->begun = f->heard = f->over = 0; f->why = NULL; f->pmt = f->pid = -1; f->to = to; }
static int sound(struct file *f, const uint8_t *p, size_t n)
{
    if (!n) return 0;
    f->heard = 1;
    return f->over = f->to->sound(f->to->arg, p, n) != 0;
}
/* the table that begins in the N bytes at P, TABLE its kind: its end without the checksum, 0: none.  (One that goes on in another packet: what is in this one) */
static size_t table(const uint8_t **p, size_t n, int kind)
{
    if (n < 1 || (size_t)(*p)[0] + 1 >= n) return 0;
    const size_t at = (size_t)(*p)[0] + 1; *p += at; n -= at;
    if (n < 12 || (*p)[0] != kind) return 0;
    const size_t end = 3 + ((size_t)((*p)[1] & 15) << 8 | (*p)[2]);
    return end < 4 ? 0 : end - 4 < n ? end - 4 : n;
}
static int packet(struct file *f)
{
    const uint8_t *p = f->p + 4; size_t n = 184; const int pid = (f->p[1] & 31) << 8 | f->p[2], first = f->p[1] & 64;
    if (f->p[1] & 0x80 || !(f->p[3] & 16)) return 0;                    /* broken on its way; no contents */
    if (f->p[3] & 32) { const size_t k = (size_t)p[0] + 1; if (k >= n) return 0; p += k; n -= k; }
    if (!pid && first) {
        const size_t end = table(&p, n, 0);
        for (size_t i = 8; i + 4 <= end; i += 4) if (p[i] || p[i + 1]) { f->pmt = (p[i + 2] & 31) << 8 | p[i + 3]; break; }
    } else if (pid == f->pmt && first) {
        const size_t end = table(&p, n, 2); int found = -1;
        if (!end) return 0;
        for (size_t i = 12 + ((size_t)(p[10] & 15) << 8 | p[11]); i + 5 <= end; i += 5 + ((size_t)(p[i + 3] & 15) << 8 | p[i + 4])) {
            const int t = p[i];
            if (t == 0x01 || t == 0x02 || t == 0x10 || t == 0x1b || t == 0x24) { f->why = "it is television, not radio"; return 1; }
            if (found < 0 && (t == 0x0f || t == 0x03 || t == 0x04)) found = (p[i + 1] & 31) << 8 | p[i + 2];       /* AAC in ADTS frames; MPEG's audio */
        }
        if (found < 0) { f->why = "it sends a kind of audio the Echo cannot play"; return 1; }
        f->pid = found;
    } else if (pid == f->pid) {
        if (f->p[3] & 0xc0) { f->why = "its sound is encrypted"; return 1; }
        if (first) { if (n < 9 || p[0] || p[1] || p[2] != 1) { f->begun = 0; return 0; } f->begun = 1; f->skip = 9 + (size_t)p[8]; }
        if (!f->begun) return 0;
        const size_t k = f->skip < n ? f->skip : n; f->skip -= k;
        return sound(f, p + k, n - k);
    }
    return 0;
}
static int begins(struct file *f)           /* what it is, by its first bytes */
{
    static const char mp4[][5] = { "ftyp", "styp", "moof", "moov", "sidx", "emsg", "prft" };
    if (!memcmp(f->p, "ID3", 3)) { f->skip = 10 + ((size_t)(f->p[6] & 127) << 21 | (size_t)(f->p[7] & 127) << 14 | (size_t)(f->p[8] & 127) << 7 | (f->p[9] & 127)) - f->n; f->n = 0; return 0; }
    for (size_t i = 0; i < sizeof mp4 / sizeof *mp4; i++) if (!memcmp(f->p + 4, mp4[i], 4)) { f->why = "it sends a kind of file the Echo cannot play (MP4)"; return 1; }
    if (f->p[0] == 0x47) { f->kind = TS; return 0; }
    f->kind = PLAIN; const size_t n = f->n; f->n = 0;
    return sound(f, f->p, n);
}
static int file_feed(void *arg, const void *d, size_t n)            /* nonzero: no more of it, WHY or OVER says why */
{
    struct file *f = arg; const uint8_t *p = d;
    if ((f->bytes += n) > FILE_BYTES) return 1;
    while (n) {
        if (f->kind == PLAIN) return sound(f, p, n);
        if (f->kind == NEW && f->skip) { const size_t k = f->skip < n ? f->skip : n; f->skip -= k; p += k; n -= k; continue; }
        if (f->kind == TS && !f->n && *p != 0x47) { p++; n--; continue; }       /* (out of step: the next one that begins like a packet) */
        const size_t all = f->kind == TS ? sizeof f->p : 10, k = all - f->n < n ? all - f->n : n;
        memcpy(f->p + f->n, p, k); f->n += k; p += k; n -= k;
        if (f->n < all) break;
        if (f->kind == TS) { f->n = 0; if (packet(f)) return 1; } else if (begins(f)) return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- one after the other */

struct hls { struct list l; struct file f; char url[HTTP_URL_MAX]; struct http_line *line; const struct hls_to *to; };

static int only_200(void *arg, int status, long long length) { (void)arg; (void)length; return status != 200; }
static void nap(const struct hls *h, long long ms) { for (; ms > 0 && !stop_is(h->to->stop); ms -= 100) usleep((useconds_t)(ms < 100 ? ms : 100) * 1000); }
/* 0: it came whole.  What failed is not said with the server's name: that would tell in the log what is listened to */
static int fetch(struct hls *h, const char *url, int (*data)(void *, const void *, size_t), void *arg, int total_s, int *status)
{
    char err[200];
    struct http r = { .url = url, .agent = h->to->agent, .redirects = 10, .verify = 1, .away = h->to->away, .connect_s = 6, .total_s = total_s, .low_s = 15, .low_bytes = 1, .stop = h->to->stop,
                      .line = &h->line, .head = only_200, .data = data, .arg = arg, .from = data == list_feed ? h->l.from : NULL, .from_cap = HTTP_URL_MAX };
    const int rc = http_run(&r, err, sizeof err);
    *status = r.status;
    return rc != HTTP_OK || r.status != 200;
}
static int file_fetch(struct hls *h, const char *url, int *status)      /* 0: some sound came of it.  Once more only when none did: nothing is heard twice */
{
    for (int go = 0; ; go++) {
        file_begin(&h->f, h->to);
        const int bad = fetch(h, url, file_feed, &h->f, 0, status);
        if (h->f.heard || h->f.why || h->f.over || stop_is(h->to->stop)) return 0;
        if (!bad || go) return -1;
        nap(h, 500);
    }
}
static int say(char *why, size_t cap, const char *what, int status)
{
    if (status && status != 200) snprintf(why, cap, "%s (HTTP %d)", what, status); else snprintf(why, cap, "%s", what);
    return HLS_DROPPED;
}
/* (HEARD: it played, now or before it was connected again, so one piece of another kind is no reason to give it up) */
static int run(struct hls *h, long long *next, char *why, size_t cap)
{
    struct list *l = &h->l; int missed = 0, lost = 0, levels = 0, heard = *next >= 0, status = 0; long long moved = limit_now();
    for (;;) {
        const long long asked = limit_now();
        list_begin(l, *next);
        int bad = fetch(h, h->url, list_feed, l, 15, &status);
        if (stop_is(h->to->stop)) return HLS_OVER;
        if (!bad) line(l);                                              /* (the last one may have no end) */
        if (bad || l->bad || !l->lines) {
            if (++missed == LOST_MAX || (status >= 400 && status < 500)) return say(why, cap, "its list does not come", status);
            nap(h, 500 * missed); continue;
        }
        missed = 0;
        if (l->lists) {
            if (!l->best) { say(why, cap, "it is television, or a kind of audio the Echo cannot play", 0); return HLS_NEVER; }
            if (levels++ == 2) { say(why, cap, "its lists name no sound", 0); return HLS_NEVER; }
            snprintf(h->url, sizeof h->url, "%s", l->best); continue;
        }
        if (l->why) { say(why, cap, l->why, 0); return heard ? HLS_DROPPED : HLS_NEVER; }
        if (l->ended && *next < 0) { say(why, cap, "it is a recording, not a station", 0); return HLS_NEVER; }
        if (l->seq < *next - BEGIN_WITH) { *next = -1; continue; }      /* it counts anew.  (A little behind is an older copy of the list, from another server of theirs) */
        snprintf(h->url, sizeof h->url, "%s", l->from);                 /* where it sent us, which may be this listener's own */
        for (int i = 0; i < l->files; i++) {
            const int none = file_fetch(h, l->file[i].url, &status);
            if (h->f.over || stop_is(h->to->stop)) return HLS_OVER;
            *next = l->file[i].at + 1;
            if (h->f.why) { say(why, cap, h->f.why, 0); return heard ? HLS_DROPPED : HLS_NEVER; }
            if (!none) lost = 0, heard = 1; else if (++lost == LOST_MAX) return say(why, cap, "its sound does not come", status);
        }
        if (l->files) moved = limit_now();
        if (l->ended) return say(why, cap, "it ended", 0);
        if (limit_now() - moved > (l->target < 12 ? l->target * 5000LL : 60000)) return say(why, cap, "nothing new comes of it", 0);
        const int ms = l->ms ? l->ms : l->target * 1000;
        if (!l->more) nap(h, asked + (l->files ? ms : ms / 2) - limit_now());
    }
}
int hls_run(const char *url, long long *next, const struct hls_to *to, char *why, size_t cap)
{
    struct hls *h = calloc(1, sizeof *h);
    if (!h) return say(why, cap, "out of memory", 0);
    h->to = to; snprintf(h->url, sizeof h->url, "%s", url);
    const int rc = run(h, next, why, cap);
    list_drop(&h->l); http_line_drop(h->line); free(h);
    return rc;
}
