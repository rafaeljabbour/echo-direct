/* Stations in HLS (src/hassmic/direct_hls.c) under ASan, with a stand-in for the network: what is taken from a list, the sound out of
 * MPEG-TS and from behind a tag, a station that goes on over lost files, a list that stands still and one that counts anew, and rubbish. */
#define _GNU_SOURCE
#include <assert.h>
#include "../../src/hassmic/direct_hls.c"

struct bytes { uint8_t p[400000]; size_t n; };
static void add(struct bytes *b, const void *d, size_t n) { assert(b->n + n <= sizeof b->p); memcpy(b->p + b->n, d, n); b->n += n; }

/* ---- a file of MPEG-TS: its tables, then SOUND in packets of 700 bytes, on PID 0x101 */
static void ts(struct bytes *b, int pid, int first, const uint8_t *d, size_t n)
{
    uint8_t p[188]; memset(p, 0xff, sizeof p); assert(n <= 184);
    p[0] = 0x47; p[1] = (uint8_t)((first ? 0x40 : 0) | pid >> 8); p[2] = (uint8_t)pid; p[3] = 0x10;
    if (n < 184) { p[3] = 0x30; p[4] = (uint8_t)(183 - n); if (n < 183) p[5] = 0; }
    memcpy(p + 188 - n, d, n); add(b, p, sizeof p);
}
static void tables(struct bytes *b, const uint8_t *types, int n)        /* the first of TYPES is on 0x101 */
{
    const uint8_t pat[] = { 0, 0, 0xb0, 17, 0, 1, 0xc1, 0, 0, 0, 0, 0xe0, 0x10, 0, 1, 0xe1, 0, 9, 9, 9, 9 }; uint8_t pmt[100] = { 0, 2, 0xb0, 0, 0, 1, 0xc1, 0, 0, 0xe1, 1, 0xf0, 2, 7, 7 }; size_t k = 15;
    for (int i = 0; i < n; i++) { const uint8_t e[] = { types[i], (uint8_t)(0xe0 | 1), (uint8_t)(1 + i), 0xf0, 3, 1, 1, 1 }; memcpy(pmt + k, e, 8); k += 8; }
    k += 4; pmt[3] = (uint8_t)(k - 4);
    ts(b, 0, 1, pat, sizeof pat); ts(b, 0x100, 1, pmt, k);
}
static void wrapped(struct bytes *b, const uint8_t *d, size_t n)
{
    for (size_t at = 0; at < n; ) {
        uint8_t pes[800] = { 0, 0, 1, 0xc0, 0, 0, 0x80, 0x80, 5, 1, 2, 3, 4, 5 }; const size_t k = n - at < 700 ? n - at : 700;
        memcpy(pes + 14, d + at, k); at += k;
        for (size_t i = 0; i < k + 14; i += 184) { ts(b, 0x101, !i, pes + i, k + 14 - i < 184 ? k + 14 - i : 184); if (i == 184) ts(b, 0x1fff, 0, pes, 184); }
    }
}
static struct bytes got; static int most = 1 << 30;
static int took(void *arg, const uint8_t *p, size_t n) { assert(arg == &got); add(&got, p, n); return (int)got.n >= most; }
static const struct hls_to to = { .agent = "x", .away = 1, .sound = took, .arg = &got };
static const char *through(const struct bytes *b, size_t piece)        /* B in pieces: why it was refused */
{
    static struct file f; file_begin(&f, &to); got.n = 0;
    for (size_t i = 0; i < b->n; i += piece) { const size_t k = b->n - i < piece ? b->n - i : piece; uint8_t *d = malloc(k); memcpy(d, b->p + i, k); const int over = file_feed(&f, d, k); free(d); if (over) break; }
    return f.why;
}

/* ---- a list, in pieces */
static struct list l;
static void read_list(const char *t, long long want, size_t piece)
{
    list_begin(&l, want); snprintf(l.from, sizeof l.from, "http://a/b/");
    for (size_t n = strlen(t), i = 0; i < n; i += piece) if (list_feed(&l, t + i, n - i < piece ? n - i : piece)) return;
    line(&l);
}

/* ---- the network: a station whose list has three files and moves by one each time it is asked for */
static int asked, lists, gone_file, still, fail_lists, restart, sent[4000], nsent, old_copy; static long long first_no = 100;
int http_join(const char *base, const char *ref, char *out, size_t cap) { if (strstr(ref, "file:")) return -1; return snprintf(out, cap, "%.*s%s", strstr(ref, "://") ? 0 : (int)(strrchr(base, '/') + 1 - base), base, ref) < (int)cap ? 0 : -1; }
void http_line_drop(struct http_line *x) { assert(!x); }
int http_run(struct http *r, char *err, size_t cap)
{
    char t[600]; struct bytes *b = NULL; int rc = HTTP_OK; snprintf(err, cap, "no"); assert(r->away == 1 && r->redirects && r->line && r->verify); asked++;
    if (asked > 900) { fprintf(stderr, "it never ends: %s\n", r->url); abort(); }
    if (r->from) snprintf(r->from, r->from_cap, "http://cdn/%s", strrchr(r->url, '/') + 1);      /* (a redirect) */
    r->status = 200;
    if (strstr(r->url, "master")) snprintf(t, sizeof t, "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\nlow\n#EXT-X-STREAM-INF:BANDWIDTH=128000\nlive\n");
    else if (strstr(r->url, "live")) {
        if (fail_lists > 0) { fail_lists--; r->status = 503; r->head(r->arg, 503, 0); return HTTP_ENDED; }
        lists++; if (lists > 3 && !still) first_no++;
        if (restart && first_no > restart) { first_no = 1; restart = 0; }
        const long long n = first_no - (old_copy && lists % 3 == 0 ? 2 : 0);
        snprintf(t, sizeof t, "#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXT-X-MEDIA-SEQUENCE:%lld\n#EXTINF:0.2,\nf%lld\n#EXTINF:0.2,\nf%lld\n#EXTINF:0.2,\nf%lld", n, n, n + 1, n + 2);
    } else {
        const int no = atoi(strrchr(r->url, 'f') + 1); assert(strstr(r->url, "http://cdn/f")); sent[nsent++] = no;
        if (no == gone_file || gone_file < 0) { r->status = 404; r->head(r->arg, 404, 0); return HTTP_ENDED; }
        b = calloc(1, sizeof *b); tables(b, (const uint8_t[]){ 0x0f }, 1); uint8_t d[1000]; memset(d, no, sizeof d); wrapped(b, d, sizeof d);
    }
    if (r->head(r->arg, 200, -1) || r->data(r->arg, b ? (void *)b->p : t, b ? b->n : strlen(t))) rc = HTTP_ENDED;
    free(b); return rc;
}
static int station(long long *next, int bytes, char *why)
{
    got.n = 0; most = bytes; asked = lists = nsent = 0; const int rc = hls_run("http://station/master", next, &to, why, 160); most = 1 << 30; return rc;
}
static void in_order(int from, int n, int without) { for (int i = 0, no = from; i < n; i++, no++) { if (no == without) no++; assert(got.p[i * 1000] == (uint8_t)no && got.p[i * 1000 + 999] == (uint8_t)no); } }

int main(void)
{
    static const char *const master = "#EXTM3U\r\n#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=530000,CODECS=\"mp4a.40.2,avc1.42C01E\",RESOLUTION=416x234\r\ntv\r\n#EXT-X-STREAM-INF:AVERAGE-BANDWIDTH=9,BANDWIDTH=321000,CODECS=\"mp4a.40.2\"\nhigh\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=\"48000\"\n# a comment\n\nlow\n#EXT-X-STREAM-INF:BANDWIDTH=211000,NAME=\"a,RESOLUTION=1\"\ngood?x=1\n#EXT-X-STREAM-INF:BANDWIDTH=128000\nmiddle\n#EXT-X-STREAM-INF:BANDWIDTH=200000,CODECS=\"ec-3\"\ndolby\n";
    for (size_t piece = 1; piece < 2000; piece = piece * 3 + 1) {
        read_list(master, -1, piece); assert(l.lists && !strcmp(l.best, "http://a/b/good?x=1") && !l.files);
        read_list("\xef\xbb\xbf#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:7\n#EXT-X-KEY:METHOD=NONE\n#EXTINF:6.4,x\na\n#EXTINF:6,\nb\n#EXT-X-DISCONTINUITY\nc\n#EXTINF:5.5\nhttp://c/d", -1, piece);
        assert(l.files == 3 && l.file[0].at == 8 && !strcmp(l.file[0].url, "http://a/b/b") && l.file[2].at == 10 && !strcmp(l.file[2].url, "http://c/d") && l.seq == 11 && l.ms == 5500 && !l.more);
    }
    read_list("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=900000,RESOLUTION=1x1\ntv\n", -1, 99); assert(l.lists && !l.best);
    read_list("<html>\n#EXTM3U\n", -1, 99); assert(l.bad);
    char *big = malloc(200000), *w = big; w += sprintf(w, "#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:1000\n"); for (int i = 0; i < 5000; i++) w += sprintf(w, "#EXTINF:6.4,\nseg-%d.ts\n", i);
    read_list(big, -1, 1000); assert(l.files == 3 && l.file[2].at == 5999 && !strcmp(l.file[2].url, "http://a/b/seg-4999.ts"));
    read_list(big, 3000, 1000); assert(l.files == FILES_MAX && l.file[0].at == 3000 && l.file[7].at == 3007 && l.more);
    w = big + sprintf(big, "#EXTM3U\n"); memset(w, 'x', 9000); strcpy(w + 9000, "\ny\nfile:///etc/passwd\n"); read_list(big, -1, 777); assert(l.files == 1 && l.file[0].at == 1 && !strcmp(l.file[0].url, "http://a/b/y")); free(big);
    read_list("#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"k\"\na\n", -1, 99); assert(strstr(l.why, "encrypted"));
    read_list("#EXTM3U\n#EXT-X-MAP:URI=\"i.mp4\"\na.m4s\n", -1, 99); assert(strstr(l.why, "cannot play"));
    list_drop(&l);
    printf("ok   lists: the best sound without pictures, the newest files, those that come next, one of 5,000 files\n");

    static struct bytes in, b; for (int i = 0; i < 5000; i++) in.p[i] = (uint8_t)(i * 7 + i / 256); in.p[0] = 0xff; in.n = 5000;
    for (size_t piece = 1; piece < 9000; piece = piece * 3 + 1) {
        b.n = 0; tables(&b, (const uint8_t[]){ 0x0f, 0x15 }, 2); wrapped(&b, in.p, in.n); assert(!through(&b, piece) && got.n == in.n && !memcmp(got.p, in.p, in.n));
        b.n = 0; tables(&b, (const uint8_t[]){ 0x04 }, 1); add(&b, "junk", 4); wrapped(&b, in.p, in.n); assert(!through(&b, piece) && got.n == in.n && !memcmp(got.p, in.p, in.n));       /* out of step */
        b.n = 0; add(&b, "ID3\4\0\0\0\0\2\1", 10); for (int i = 0; i < 257; i++) add(&b, "\xff", 1); add(&b, "ID3\4\0\0\0\0\0\2xx", 12); add(&b, in.p, in.n); assert(!through(&b, piece) && got.n == in.n && !memcmp(got.p, in.p, in.n));
        b.n = 0; tables(&b, (const uint8_t[]){ 0x0f, 0x1b }, 2); wrapped(&b, in.p, in.n); assert(strstr(through(&b, piece), "television") && !got.n);
        b.n = 0; tables(&b, (const uint8_t[]){ 0x81 }, 1); wrapped(&b, in.p, in.n); assert(strstr(through(&b, piece), "audio") && !got.n);
        b.n = 0; add(&b, "\0\0\0\x1cstypmsdh", 12); add(&b, in.p, in.n); assert(strstr(through(&b, piece), "MP4") && !got.n);
    }
    b.n = 0; tables(&b, (const uint8_t[]){ 0x0f }, 1); const size_t at = b.n; wrapped(&b, in.p, in.n); b.p[at + 3] |= 0x80; assert(strstr(through(&b, 500), "encrypted"));
    printf("ok   files: the sound out of its packets whole, a tag skipped; pictures, MP4 and what is encrypted refused\n");

    char why[160] = ""; long long next = -1;
    assert(station(&next, 9000, why) == HLS_OVER); in_order(100, 9, -1); assert(nsent == 9 && next == 108);      /* (its last one was not finished) */
    printf("ok   a station: every file once, in order\n");
    gone_file = 112; assert(station(&next, 9000, why) == HLS_OVER); in_order(108, 9, 112); gone_file = 0;
    printf("ok   connected again it goes on where it was; a lost file is asked for twice, then left out\n");
    const int began = (int)next; fail_lists = 2; old_copy = 1; assert(station(&next, 6000, why) == HLS_OVER); in_order(began, 6, -1); old_copy = 0;
    printf("ok   its list fails twice, and is an older one now and then: nothing is heard twice\n");
    restart = (int)next; assert(station(&next, 9000, why) == HLS_OVER && next < 20); printf("ok   it counts anew: goes on with the newest\n");
    still = 1; assert(station(&next, 90000, why) == HLS_DROPPED && strstr(why, "nothing new")); still = 0; printf("ok   its list stands still: waited for, then connected again\n");
    gone_file = -1; assert(station(&next, 90000, why) == HLS_DROPPED && strstr(why, "404") && !got.n); gone_file = 0;
    fail_lists = 100; assert(station(&next, 90000, why) == HLS_DROPPED && strstr(why, "503") && asked < 6); fail_lists = 0; printf("ok   no files, no list: said why\n");
    volatile int stop = 1; struct hls_to t = to; t.stop = &stop; next = -1; assert(hls_run("http://station/live", &next, &t, why, sizeof why) == HLS_OVER);

    srand(7); long out = 0;                                 /* nothing read or written out of place (ASan) */
    for (int round = 0; round < 6000; round++) {
        b.n = 0; tables(&b, (const uint8_t[]){ 0x0f, (uint8_t)rand() }, 2); wrapped(&b, in.p, 2000);
        for (int i = rand() % 30; i > 0; i--) b.p[(size_t)rand() % (i % 2 ? b.n : 376)] = (uint8_t)rand();
        if (round % 4 == 0) for (size_t i = 0; i < b.n; i++) b.p[i] = i % 188 ? (uint8_t)rand() : 0x47;
        through(&b, 1 + (size_t)rand() % 900); out += (long)got.n;
        char x[500]; size_t n = strlen(master) < 499 ? strlen(master) : 499; memcpy(x, master, n); x[n] = 0; for (int i = rand() % 20; i > 0; i--) x[9 + (size_t)rand() % (n - 9)] = "#,=\"\n:9 \x80"[rand() % 9];
        read_list(x, rand() % 3 - 1, 1 + (size_t)rand() % 100); list_drop(&l);
    }
    assert(out > 0); printf("ok   rubbish\nPASS\n");
    return 0;
}
