/* A podcast's feed (src/hassmic/direct_podcast.c), under ASan: in pieces of every size, dates and lengths as shows write
 * them, orders, an episode looked for, and rubbish. */
#define _GNU_SOURCE
#include <assert.h>
#include "../../src/hassmic/direct_podcast.c"

int aac_stream_usable(void) { return 0; }
int duck_sleep_left(void) { return 0; }
int statefile_write(const char *p, mode_t m, const void *d, size_t n) { (void)p; (void)m; (void)d; (void)n; return 0; }
void player_now(struct player_now *n) { memset(n, 0, sizeof *n); }
void player_start(const struct tune_source *of, const struct tune *t, int n, int at) { (void)of; (void)t; (void)n; (void)at; }
int player_more(const struct tune_source *of, const struct tune *t, int n, const char *id) { (void)of; (void)t; (void)n; (void)id; return 0; }
int player_skip(int dir) { return dir * 0; }
int player_go(void) { return 0; }
int player_seek(int s) { return s * 0; }
int player_settled(int ms, const struct limit *l, struct tune *t, char *why, size_t cap) { (void)ms; (void)l; (void)t; (void)why; (void)cap; return 0; }
static struct buf rss; static size_t piece, went;
int http_run(struct http *r, char *err, size_t cap)
{
    snprintf(err, cap, "none"); r->status = 200; went = 0;
    for (size_t k; went < rss.n; went += k) { k = rss.n - went < piece ? rss.n - went : piece; char *d = malloc(k); memcpy(d, rss.p + went, k); int end = r->data(r->arg, d, k); free(d); if (end) return HTTP_ENDED; }
    return HTTP_OK;
}
static void episode(int i, long long date)
{
    time_t t = date; struct tm tm; char d[60]; gmtime_r(&t, &tm); strftime(d, sizeof d, "%a, %d %b %Y %H:%M:%S GMT", &tm);
    putf(&rss, "<item>\n<title>Number %d</title><guid>g%d</guid><pubDate>%s</pubDate><enclosure type=\"audio/mpeg\"\n url = \"https://a/%d.mp3\" /></item>", i, i, d, i);
}
static void chapter(int i, int no, long long date)      /* of a serial: NO its number, DATE, 0: neither */
{
    time_t t = date; struct tm tm; char d[60]; gmtime_r(&t, &tm); strftime(d, sizeof d, "%a, %d %b %Y %H:%M:%S GMT", &tm);
    putf(&rss, "<item><title><![CDATA[Number %d]]></title>", i); if (no) putf(&rss, "<itunes:episode><![CDATA[%d]]></itunes:episode>", no); if (date) putf(&rss, "<pubDate>%s</pubDate>", d);
    putf(&rss, "<enclosure url=\"https://a/%d.mp3\" length=\"0\" type=\"audio/mpeg\" /><itunes:duration>\n <![CDATA[00:25:20]]>\n</itunes:duration></item>", i);
}
#define SERIAL "<rss><channel><title>S</title><itunes:type> serial\n</itunes:type><itunes:owner><itunes:name>x</itunes:name></itunes:owner>"
static int number(const struct tune *t) { return atoi(t->name + 7); }

int main(void)
{
    static const struct { const char *s; long long t; } dates[] = { { "Sat, 26 Dec 2026 06:00:00 -0500", 1798282800 }, { "26 Dec 2026 11:00 GMT", 1798282800 }, { "Sat, 26 December 2026 11:00:00 +0000", 1798282800 }, { "Sat, 26 Dec 2026 06:00:00 EST", 1798282800 },
        { "Sat, 26 Dec 26 04:00:00 PDT", 1798282800 }, { "2026-12-26T12:00:00+01:00", 1798282800 }, { "2026-12-26T11:00:00.123Z", 1798282800 }, { "2026-12-26 11:00", 1798282800 }, { "yesterday", 0 }, { "", 0 }, { "Sat, 26 Foo 2026 06:00:00 -0500", 0 }, { "99999999999 Dec 2026", 0 } };
    for (size_t i = 0; i < sizeof dates / sizeof *dates; i++) if (date_of(dates[i].s) != dates[i].t) { fprintf(stderr, "%s: %lld\n", dates[i].s, date_of(dates[i].s)); return 1; }
    assert(secs_of("1:02:03") == 3723 && secs_of("31:20") == 1880 && secs_of("1880") == 1880 && !secs_of("") && !secs_of("-4") && !secs_of("99999999999999999999"));
    char w[200]; strcpy(w, " a &amp;amp;\n &lt;b&gt; &#233;&#x1F600; &#0;&#xD800;&no; \xff\xc3 \xe2\x82 z&"); plain(w); assert(!strcmp(w, "a &amp; <b> \xc3\xa9\xf0\x9f\x98\x80 &#0;&#xD800;&no; z&"));
    printf("ok   dates, lengths, entities\n");

    struct feed *f = malloc(sizeof *f); char id[40]; const long long day = 86400, now = 1798282800;
    for (piece = 1; piece < 100000; piece = piece * 7 + 1) {
        puts_(&rss, "<rss><channel><title>S</title>"); for (int i = 100; i > 0; i--) episode(i, now + i * day); puts_(&rss, "</channel></rss>");
        assert(!feed_read(f, "http://a", NULL, NULL) && f->n == TUNES_MAX && number(&f->list[f->n - 1]) == 100 && number(&f->list[0]) == 101 - TUNES_MAX && !strcmp(f->list[0].url, "https://a/81.mp3")); assert(piece > 1000 || went < rss.n / 4);
        id_of("g50", id); assert(!feed_read(f, "http://a", id, NULL) && f->n == TUNES_MAX); int at = 0; while (strcmp(f->list[at].id, id)) at++; assert(at == TUNES_MAX / 2 && number(&f->list[at]) == 50 && number(&f->list[at + 1]) == 51);
        id_of("g99", id); assert(!feed_read(f, "http://a", id, NULL) && number(&f->list[f->n - 1]) == 100); id_of("g2", id); assert(!feed_read(f, "http://a", id, NULL) && number(&f->list[0]) == 1); id_of("gone", id); assert(!feed_read(f, "http://a", id, NULL) && !f->n);
        buf_free(&rss); for (int i = 1; i <= 100; i++) episode(i, now + i * day);        /* the oldest first */
        assert(!feed_read(f, "http://a", NULL, NULL) && number(&f->list[f->n - 1]) == 100 && f->n == TUNES_MAX); buf_free(&rss);
        episode(1, now); episode(3, now + 2 * day); episode(2, now + day); assert(!feed_read(f, "http://a", NULL, NULL) && f->n == 3 && number(&f->list[2]) == 3 && number(&f->list[1]) == 2); buf_free(&rss);
    }
    printf("ok   the newest, those around one, every order, pieces of every size\n");

    /* a serial from its beginning: a book in its order without dates; the newest first by date, or by number where all have one date; a season put out at once without numbers */
    for (piece = 1; piece < 100000; piece = piece * 7 + 1) {
        puts_(&rss, SERIAL); for (int i = 1; i <= 60; i++) chapter(i, piece % 2 ? i : 0, 0);
        assert(!feed_read(f, "http://a", NULL, NULL) && f->serial && f->n == TUNES_MAX && number(&f->list[0]) == 1 && number(&f->list[19]) == 20 && f->list[0].secs == 1520 && !f->list[0].date); assert(piece > 1000 || went < rss.n / 2);
        id_of("https://a/20.mp3", id); assert(!feed_read(f, "http://a", id, NULL) && number(&f->list[0]) == 11 && number(&f->list[19]) == 30); id_of("https://a/60.mp3", id); assert(!feed_read(f, "http://a", id, NULL) && number(&f->list[f->n - 1]) == 60); buf_free(&rss);
        for (int way = 0; way < 3; way++) {
            puts_(&rss, SERIAL); for (int i = 60; i > 0; i--) chapter(i, way == 1 ? i : 0, way ? now : now + i * day);
            assert(!feed_read(f, "http://a", NULL, NULL) && f->n == TUNES_MAX && number(&f->list[0]) == 1 && number(&f->list[19]) == 20);
            id_of("https://a/40.mp3", id); assert(!feed_read(f, "http://a", id, NULL)); int at = 0; while (strcmp(f->list[at].id, id)) at++; assert(number(&f->list[at]) == 40 && number(&f->list[at + 1]) == 41 && number(&f->list[at - 1]) == 39); buf_free(&rss);
        }
        puts_(&rss, SERIAL); for (int i = 1; i <= 60; i++) chapter(i, i, now); assert(!feed_read(f, "http://a", NULL, NULL) && number(&f->list[0]) == 1 && number(&f->list[19]) == 20); buf_free(&rss);
        puts_(&rss, "<rss><channel><itunes:type>episodic</itunes:type>"); for (int i = 60; i > 0; i--) chapter(i, i, now + i * day); assert(!feed_read(f, "http://a", NULL, NULL) && !f->serial && number(&f->list[19]) == 60); buf_free(&rss);
    }
    printf("ok   a serial from its first, in whatever order it comes\n");

    struct said s; const char *const *const fillers = show_words;
#define score(w, name, by) score(w, name, by, fillers)
    said_of(&s, "the daily new york times", fillers); assert(score(&s, "The Daily", "The New York Times") > score(&s, "The Daily Stoic", "New York Times") && !score(&s, "Hard Fork", "The New York Times"));
    said_of(&s, "conan o'brien needs a friend", fillers); assert(score(&s, "Conan O\xe2\x80\x99" "Brien Needs A Friend", "Team Coco") >= 100); said_of(&s, "serial", fillers); assert(score(&s, "Serial", "x") > score(&s, "Serial Killers", "x"));
#undef score
    struct said v; said_of(&v, "the moby dick by herman melville", book_words); assert(score(&v, "Moby Dick, or the Whale", "Herman Melville", book_words) > 60 && score(&v, "Moby Dick", "Herman Melville", book_words) >= EXACT);
    pthread_mutex_lock(&P.lock); P.n = 2; strcpy(P.h[0].s.name, "The Daily"); strcpy(P.h[1].s.name, "Treasure Island"); P.h[1].s.of = directory_of("book"); assert(directory_of("station") == -1);
    assert(heard_as("", -1) == 0 && heard_as("", 1) == 1 && heard_as("my book", -1) == 1 && heard_as("my podcast", 1) == 2 && heard_as("treasure island", -1) == 1 && heard_as("treasure island", 0) == 2 && heard_as("dracula", 1) == 2); P.n = 0; memset(P.h, 0, sizeof P.h); pthread_mutex_unlock(&P.lock);
    printf("ok   which show or book is meant\n");

    static const char *const bits[] = { "<item>", "</item>", "<title>", "</title>", "<![CDATA[", "]]>", "<!--", "-->", "<enclosure url='", "' type=\"audio/mpeg\"/>", "http://a/b.mp3", "<guid>", "</guid>", "<pubDate>", "</pubDate>", "&#x", ";", "&amp;", "\"", ">", "<", "\xc3", "2026-12-26T", "<itunes:duration>9:", "</itunes:duration>", "=", " url=", "]", "<itunes:type>serial</itunes:type>", "<itunes:type>", "<itunes:episode>7", "</itunes:episode>" };
    srand(7); long taken = 0;
    for (int round = 0; round < 30000; round++) {
        piece = 1 + (size_t)rand() % 60; for (int i = rand() % 60; i > 0; i--) { puts_(&rss, bits[(size_t)rand() % (sizeof bits / sizeof *bits)]); if (rand() % 40 == 0) for (int k = rand() % 3000; k > 0; k--) put(&rss, &(char){ (char)(1 + rand() % 255) }, 1); }
        if (round % 2) { for (int i = 0; i < 4; i++) episode(i, now + i * day); for (int i = rand() % 12; i > 0; i--) rss.p[(size_t)rand() % rss.n] = (char)(1 + rand() % 255); }
        if (!feed_read(f, "http://a", round % 3 ? NULL : "x", NULL)) taken += f->n;
        for (int i = 0; i < f->n; i++) assert(memchr(f->list[i].name, 0, sizeof f->list[i].name) && memchr(f->list[i].url, 0, sizeof f->list[i].url));
        buf_free(&rss);
    }
    assert(taken > 100); free(f);
    printf("ok   rubbish\nPASS\n");
    return 0;
}
