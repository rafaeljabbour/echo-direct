/* Server-sent events (src/hassmic/direct_events.c), under ASan: each stream is read whole, cut in two at every place, and byte by byte, and always says the same */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/hassmic/direct_events.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); abort(); } } while (0)

static struct buf got; static int most_events;          /* each event's data and a | */
static int event(void *arg, struct buf *data)
{
    CHECK(arg == &got && data->n && strlen(data->p) <= data->n);
    put(&got, data->p, data->n); puts_(&got, "|");
    if (data->n % 2) buf_free(data);        /* (one that keeps the buffer leaves such a one) */
    return --most_events == 0;
}
static struct events fresh(size_t most) { got.n = 0; put(&got, "", 0); most_events = 1000; return (struct events){ .most = most, .event = event, .arg = &got }; }
static int feed(struct events *e, const char *s, size_t n) { char *d = malloc(n ? n : 1); if (n) memcpy(d, s, n); int rc = events_take(e, d, n); free(d); return rc; }     /* (nothing beyond N may be looked at) */
/* S gives WANT, and what an end adds to it END */
static void reads(int at, const char *s, size_t n, const char *want, const char *end, const char *id, long retry)
{
    for (size_t cut = 0; cut <= n + 1; cut++) {         /* N + 1: byte by byte */
        struct events e = fresh(100);
        if (cut <= n) { CHECK(!feed(&e, s, cut)); CHECK(!feed(&e, s + cut, n - cut)); } else for (size_t i = 0; i < n; i++) CHECK(!feed(&e, s + i, 1));
        int ok = !strcmp(got.p, want) && !strcmp(e.id, id) && e.retry_ms == retry; size_t was = got.n;
        CHECK(!events_end(&e)); ok &= !strcmp(got.p + was, end);
        if (!ok) { fprintf(stderr, "%d, cut at %zu: \"%s\", id \"%s\", wait %ld\n", at, cut, got.p, e.id, e.retry_ms); abort(); }
        events_free(&e);
    }
}
#define READS(s, want, end, id, retry) reads(__LINE__, s, sizeof s - 1, want, end, id, retry)

int main(void)
{
    READS("", "", "", "", 0);
    READS("data: a\n\ndata: b\n\n", "a|b|", "", "", 0);
    READS("data: a\r\n\r\ndata: b\r\n\r\n", "a|b|", "", "", 0);
    READS("data: a\r\rdata: b\r\r", "a|b|", "", "", 0);
    READS("data: a\r\n\ndata: b\n\r\ndata: c\r\n\rdata: d\n\r", "a|b|c|d|", "", "", 0);
    READS("data:a\n\ndata:  b\n\ndata: c: d\n\n", "a| b|c: d|", "", "", 0);                    /* one space goes, no more */
    READS("data: {\"a\":\ndata: 1,\ndata:\ndata: \"b\":2}\n\n", "{\"a\":\n1,\n\n\"b\":2}|", "", "", 0);       /* several lines of one */
    READS(": hello\n\n:\n\nevent: x\n: in between\ndata: a\n:\n\n", "a|", "", "", 0);          /* comments, names, events without data */
    READS("data\n\ndata:\n\n\n\n", "", "", "", 0);
    READS("dat: x\ndatas: x\n data: x\nData: x\n\n", "", "", "", 0);
    READS("data: a\n\ndata: b\n", "a|", "b|", "", 0);                                         /* no empty line at the end, no line end, half an end */
    READS("data: a\n\ndata: b", "a|", "b|", "", 0);
    READS("data: a\r\n\r\ndata: b\r", "a|", "b|", "", 0);
    READS("data: a\0b\n\n", "a", "", "", 0);                                                  /* (IS "a", its NUL and more: strcmp sees the first of it) */
    READS("id: 7\nretry: 300\ndata: a\n\nid: 8\ndata: b", "a|", "b|", "7", 300);              /* what is not over has no id yet */
    READS("id: 7\ndata: \n\nretry: x\nretry\n\n", "", "", "7", 0);                             /* an id without data counts; it stays */
    READS("id: 7\ndata: a\n\nid\n\n", "a|", "", "", 0);
    READS("id: 7\ndata: a\n\nid: a\tb\n\n", "a|", "", "", 0);

    /* an id that is too long, and one that just fits */
    char long_[260] = "id: "; memset(long_ + 4, 'i', 200); strcpy(long_ + 204, "\n\n");
    struct events e = fresh(1000); CHECK(!feed(&e, long_, strlen(long_)) && !e.id[0]); CHECK(!feed(&e, long_ + 1, 0)); strcpy(long_ + 203, "\n\n"); CHECK(!feed(&e, long_, strlen(long_)) && strlen(e.id) == 199); events_free(&e);

    /* the limit: of a line, of the lines of one event together, and not of events one after another */
    char big[120]; memset(big, 'x', sizeof big); memcpy(big, "data: ", 6);
    e = fresh(100); CHECK(!feed(&e, big, 100) && !feed(&e, "\n\n", 2) && got.n == 95); for (int i = 0; i < 20; i++) CHECK(!feed(&e, big, 90) && !feed(&e, "\r\n\r\n", 4)); events_free(&e);
    e = fresh(100); CHECK(feed(&e, big, 101) == -1); events_free(&e);
    e = fresh(100); for (int i = 0; i < 100; i++) CHECK(!feed(&e, big + i, 1)); CHECK(feed(&e, "x", 1) == -1 && !got.n); events_free(&e);
    e = fresh(100); CHECK(!feed(&e, big, 60) && !feed(&e, "\n", 1) && feed(&e, big, 60) == -1); events_free(&e);
    e = fresh(100); CHECK(!feed(&e, ":", 1)); int rc = 0; for (int i = 0; i < 200 && !rc; i++) rc = feed(&e, "c", 1); CHECK(rc == -1); events_free(&e);

    /* it has enough: nothing after it is read, not at the end either */
    e = fresh(100); most_events = 2; CHECK(feed(&e, "data: a\n\ndata: b\n\ndata: c\n\n", 27) == 1 && !strcmp(got.p, "a|b|")); events_free(&e);
    e = fresh(100); most_events = 1; CHECK(!feed(&e, "data: a", 7) && events_end(&e) == 1 && !strcmp(got.p, "a|")); events_free(&e);

    /* cut off, and the rest from another answer: what was not over comes again */
    e = fresh(100); CHECK(!feed(&e, "id: 1\ndata: a\n\nid: 2\ndata: b\ndat", 32)); events_again(&e); CHECK(!strcmp(e.id, "1") && !feed(&e, "data: B\n\n", 9) && !strcmp(e.id, "1") && !strcmp(got.p, "a|B|")); events_free(&e);
    e = fresh(100); CHECK(!feed(&e, "data: a\n\r", 9)); events_again(&e); CHECK(!feed(&e, "\ndata: b\n\n", 10) && !strcmp(got.p, "a|b|")); events_free(&e);

    /* any bytes at all */
    static const char some[] = "\n\r: \0dataid7{}\xff"; srand(1);
    for (int i = 0; i < 20000; i++) { e = fresh(60); char d[80]; rc = 0; for (int k = 0; k < 4 && !rc; k++) { size_t n = (size_t)rand() % sizeof d; for (size_t x = 0; x < n; x++) d[x] = some[(size_t)rand() % (sizeof some - 1)]; if (rand() % 3 && n > 6) memcpy(d, "data: ", 6); rc = feed(&e, d, n); } if (!rc) events_end(&e); events_free(&e); }
    buf_free(&got);
    puts("direct_events: ok");
    return 0;
}
