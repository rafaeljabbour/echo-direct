/* ical.c: calendars as Google, Outlook and iCloud write them, against what is on by hand and by python's recurring-ical-events */
#include "ical.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* as on the Echo, where time_t has 32 bits (the linker puts this in front of the C library's) */
time_t __real_mktime(struct tm *t);
time_t __wrap_mktime(struct tm *t) { time_t at = __real_mktime(t); return at == (int32_t)at ? at : -1; }

static char told[8000];
static int each(void *arg, const struct ical_event *e)
{
    char a[40], b[40]; time_t s = (time_t)e->start, t = (time_t)e->end; struct tm x, y; (void)arg;
    strftime(a, sizeof a, "%m-%d %H:%M", localtime_r(&s, &x)); strftime(b, sizeof b, "%m-%d %H:%M", localtime_r(&t, &y));
    size_t n = strlen(told);
    snprintf(told + n, sizeof told - n, "%s%s %s%s%s%s%s\n", a, e->all_day ? " all day" : "", b, *e->what ? " " : "", e->what, *e->where ? " @" : "", e->where);
    return 0;
}
static long long at(int y, int m, int d) { struct tm t = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_isdst = -1 }; return mktime(&t); }
static struct ical *read_all(const char *text, size_t n, size_t step, int *kept)
{
    struct ical *c = ical_new(at(2026, 1, 1), at(2027, 12, 31)); int rc = 0;
    for (size_t i = 0; i < n && !rc; i += step) rc = ical_feed(c, text + i, step < n - i ? step : n - i);
    *kept = ical_done(c);
    return c;
}
static const char *on(struct ical *c, long long from, long long to, const char *search) { told[0] = 0; ical_each(c, from, to, search, each, NULL); return told; }
static void is(const char *got, const char *want) { if (strcmp(got, want)) { printf("got:\n%swant:\n%s", got, want); exit(1); } }

#define ZONE(id, dstart, drule, sstart, srule) "BEGIN:VTIMEZONE\r\nTZID:" id "\r\nX-LIC-LOCATION:" id "\r\nBEGIN:DAYLIGHT\r\nTZOFFSETFROM:" dstart "\r\nRRULE:" drule "\r\nEND:DAYLIGHT\r\nBEGIN:STANDARD\r\nTZOFFSETFROM:" sstart "\r\nRRULE:" srule "\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n"
#define TORONTO ZONE("America/Toronto", "-0500\r\nTZOFFSETTO:-0400\r\nTZNAME:EDT\r\nDTSTART:19700308T020000", "FREQ=YEARLY;BYMONTH=3;BYDAY=2SU", "-0400\r\nTZOFFSETTO:-0500\r\nTZNAME:EST\r\nDTSTART:19701101T020000", "FREQ=YEARLY;BYMONTH=11;BYDAY=1SU")
#define BERLIN ZONE("W. Europe Standard Time", "+0100\r\nTZOFFSETTO:+0200\r\nDTSTART:16010101T020000", "FREQ=YEARLY;INTERVAL=1;BYDAY=-1SU;BYMONTH=3", "+0200\r\nTZOFFSETTO:+0100\r\nDTSTART:16010101T030000", "FREQ=YEARLY;INTERVAL=1;BYDAY=-1SU;BYMONTH=10")
#define EVENT(x) "BEGIN:VEVENT\r\n" x "\r\nEND:VEVENT\r\n"
#define HEAD "BEGIN:VCALENDAR\r\nPRODID:-//Google Inc//Google Calendar 70.9054//EN\r\nVERSION:2.0\r\nX-WR-CALNAME:Family\r\n"
static const char family[] = HEAD TORONTO BERLIN
    /* a weekly one over the end of summer time, once left out, once moved, once called off */
    EVENT("DTSTART;TZID=America/Toronto:20260903T180000\r\nDTEND;TZID=America/Toronto:20260903T193000\r\nRRULE:FREQ=WEEKLY;UNTIL=20261203T235959Z;BYDAY=TH\r\nEXDATE;TZID=America/Toronto:20261022T180000\r\nUID:swim@x\r\nLOCATION:Pool\\, 12 King St\\nToronto\r\nDESCRIPTION:Bring towels: SUMMARY:no\r\nSUMMARY:Swimming with \r\n Anna\\; bring goggl\r\n\tes")
    EVENT("DTSTART;TZID=America/Toronto:20261030T170000\r\nDTEND;TZID=America/Toronto:20261030T183000\r\nUID:swim@x\r\nRECURRENCE-ID;TZID=America/Toronto:20261029T180000\r\nSUMMARY:Swimming (moved)")
    EVENT("DTSTART;TZID=America/Toronto:20261112T180000\r\nDTEND;TZID=America/Toronto:20261112T193000\r\nUID:swim@x\r\nRECURRENCE-ID;TZID=America/Toronto:20261112T180000\r\nSTATUS:CANCELLED\r\nSUMMARY:Swimming")
    /* made in Berlin with Outlook, at 9 there: 3 in Toronto, but 4 in the week when only Europe has changed its clocks; its alarm is not an event */
    EVENT("UID:call\r\nSUMMARY:Call\r\nDTSTART;TZID=\"W. Europe Standard Time\":20261005T090000\r\nDURATION:PT45M\r\nRRULE:FREQ=WEEKLY;INTERVAL=2;WKST=MO;BYDAY=MO,WE;COUNT=6\r\nBEGIN:VALARM\r\nTRIGGER:-PT15M\r\nDURATION:PT5M\r\nSUMMARY:Alarm\r\nEND:VALARM")
    EVENT("UID:b\r\nSUMMARY:Birthday \xc3\x89lodie\r\nDTSTART;VALUE=DATE:19920229\r\nDTEND;VALUE=DATE:19920301\r\nRRULE:FREQ=YEARLY")
    EVENT("UID:t\r\nSUMMARY:Trip\r\nDTSTART;VALUE=DATE:20261224\r\nDTEND;VALUE=DATE:20270103")
    EVENT("UID:u\r\nSUMMARY:Flight\r\nDTSTART:20261225T023000Z\r\nDTEND:20261225T100000Z")
    EVENT("UID:p\r\nSUMMARY:Pay day\r\nDTSTART;VALUE=DATE:20260130\r\nRRULE:FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1")
    EVENT("UID:c\r\nSUMMARY:Club\r\nDTSTART:20261201T200000\r\nRDATE:20261208T200000,20261220T190000")
    EVENT("UID:o\r\nSUMMARY:Long ago\r\nDTSTART:20060503T120000Z\r\nDTEND:20060503T130000Z")
    "END:VCALENDAR\r\n";

int main(void)
{
    int kept; setenv("TZ", "America/Toronto", 1); tzset();
    for (size_t step = 1; step < 5000; step = step * 3 + 1) {
        struct ical *c = read_all(family, sizeof family - 1, step, &kept);
        assert(kept == 9);
        is(on(c, at(2026, 10, 15), at(2026, 11, 20), "swim"),
           "10-15 18:00 10-15 19:30 Swimming with Anna; bring goggles @Pool, 12 King St Toronto\n11-05 18:00 11-05 19:30 Swimming with Anna; bring goggles @Pool, 12 King St Toronto\n"
           "11-19 18:00 11-19 19:30 Swimming with Anna; bring goggles @Pool, 12 King St Toronto\n10-30 17:00 10-30 18:30 Swimming (moved)\n");
        is(on(c, at(2026, 12, 1), at(2027, 6, 1), "KING ST"), "12-03 18:00 12-03 19:30 Swimming with Anna; bring goggles @Pool, 12 King St Toronto\n");
        is(on(c, at(2026, 10, 1), at(2027, 1, 1), "call"), "10-05 03:00 10-05 03:45 Call\n10-07 03:00 10-07 03:45 Call\n10-19 03:00 10-19 03:45 Call\n10-21 03:00 10-21 03:45 Call\n11-02 03:00 11-02 03:45 Call\n11-04 03:00 11-04 03:45 Call\n");
        is(on(c, at(2026, 12, 24), at(2026, 12, 25), NULL), "12-24 00:00 all day 01-03 00:00 Trip\n12-24 21:30 12-25 05:00 Flight\n");
        is(on(c, at(2027, 1, 2), at(2027, 1, 3), NULL), "12-24 00:00 all day 01-03 00:00 Trip\n");
        is(on(c, at(2027, 1, 3), at(2027, 1, 4), NULL), "");
        is(on(c, at(2026, 2, 1), at(2026, 6, 2), "pay"), "02-27 00:00 all day 02-28 00:00 Pay day\n03-31 00:00 all day 04-01 00:00 Pay day\n04-30 00:00 all day 05-01 00:00 Pay day\n05-29 00:00 all day 05-30 00:00 Pay day\n");
        is(on(c, at(2026, 1, 1), at(2027, 12, 31), "\xc3\x89lodie"), "");        /* (the 29th of February: next in 2028) */
        is(on(c, at(2026, 12, 1), at(2026, 12, 31), "club"), "12-01 20:00 12-01 20:00 Club\n12-08 20:00 12-08 20:00 Club\n12-20 19:00 12-20 19:00 Club\n");
        ical_free(c);
    }
    /* between the two changes of the clocks: Berlin's on 2026-10-25, Toronto's on 2026-11-01 */
    static const char one[] = HEAD BERLIN EVENT("UID:1\r\nSUMMARY:x\r\nDTSTART;TZID=W. Europe Standard Time:20261028T090000\r\nDTEND;TZID=W. Europe Standard Time:20261028T100000") "END:VCALENDAR";
    struct ical *c = read_all(one, sizeof one - 1, 7, &kept); assert(kept == 1); is(on(c, at(2026, 10, 1), at(2026, 11, 20), NULL), "10-28 04:00 10-28 05:00 x\n"); ical_free(c);
    /* no calendars, or not whole */
    static const char *const bad[] = { "<!doctype html><html>", "", "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n", "{\"error\":1}" };
    for (int i = 0; i < 4; i++) { c = read_all(bad[i], strlen(bad[i]), 5, &kept); assert(kept == -1); ical_free(c); }
    c = read_all("BEGIN:VCALENDAR\nEND:VCALENDAR\n", 31, 5, &kept); assert(kept == 0); ical_free(c);
    /* far years, with a clock that ends in 2038 as the Echo's does (mktime below) */
    static const char far[] = HEAD EVENT("UID:1\r\nSUMMARY:x\r\nDTSTART:20260601T090000\r\nDTEND:20260601T100000\r\nRRULE:FREQ=MONTHLY;UNTIL=20991231T235959") EVENT("UID:2\r\nSUMMARY:y\r\nDTSTART:20260601T090000\r\nDTEND:20450701T100000") "END:VCALENDAR";
    c = read_all(far, sizeof far - 1, 7, &kept); assert(kept == 2); is(on(c, at(2026, 7, 1), at(2026, 7, 2), NULL), "07-01 09:00 07-01 10:00 x\n06-01 09:00 07-01 10:00 y\n"); ical_free(c);
    /* entries that ask for days without end: each a thousand years long, on every day of them; counted out by the last day of each year */
    static const char zoned[] = "UID:%d\r\nDTSTART;TZID=America/Toronto:10130601T180000\r\nDTEND;TZID=America/Toronto:20261203T193000\r\nRRULE:FREQ=DAILY;UNTIL=20270203T235959Z", counted[] = "UID:%d\r\nDTSTART:20260101T180000\r\nRRULE:FREQ=YEARLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-366;COUNT=999";
    for (int which = 0; which < 2; which++) {
        char *big = malloc(700000); size_t n = (size_t)sprintf(big, "%s", HEAD TORONTO); clock_t began = clock();
        for (int i = 0; i < 3000; i++) { n += (size_t)sprintf(big + n, "BEGIN:VEVENT\r\n"); n += (size_t)sprintf(big + n, which ? counted : zoned, i); n += (size_t)sprintf(big + n, "\r\nEND:VEVENT\r\n"); }
        n += (size_t)sprintf(big + n, "END:VCALENDAR\r\n");
        c = read_all(big, n, 1000, &kept); assert(kept == (which ? -1 : 3000));
        if (!which) assert(ical_each(c, at(2026, 1, 1), at(2027, 1, 1), NULL, each, NULL) == -1);
        ical_free(c); free(big); assert(clock() - began < 20 * CLOCKS_PER_SEC);
    }
    /* every day that a daily rule names by its place in the month, the last one too wherever it stands in the list */
    static const char ends[] = HEAD EVENT("UID:e\r\nSUMMARY:Rent\r\nDTSTART;VALUE=DATE:20260115\r\nRRULE:FREQ=DAILY;BYMONTHDAY=15,-1") "END:VCALENDAR\r\n";
    c = read_all(ends, sizeof ends - 1, 1000, &kept); assert(kept == 1);
    is(on(c, at(2026, 2, 1), at(2026, 3, 1), NULL), "02-15 00:00 all day 02-16 00:00 Rent\n02-28 00:00 all day 03-01 00:00 Rent\n"); ical_free(c);
    /* a zone's offset that is empty is none: not what the line before happened to have at that place */
    static const char empty[] = HEAD "BEGIN:VTIMEZONE\r\nTZID:Odd\r\nBEGIN:STANDARD\r\nDTSTART:19700101T000000\r\nTZOFFSETFROM:+0000\r\nX-AAAAAAAAA:0900\r\nTZOFFSETTO:\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n"
        EVENT("UID:n\r\nSUMMARY:Noon\r\nDTSTART;TZID=Odd:20260610T120000") "END:VCALENDAR\r\n";
    c = read_all(empty, sizeof empty - 1, 1000, &kept); assert(kept == 1);
    is(on(c, at(2026, 6, 1), at(2026, 7, 1), NULL), "06-10 08:00 06-10 08:00 Noon\n"); ical_free(c);
    /* rubbish: nothing breaks (the sanitizers watch), and nothing takes forever */
    srand(1); char *t = malloc(sizeof family);
    for (int i = 0; i < 500; i++) {
        memcpy(t, family, sizeof family);
        for (int k = rand() % 12; k >= 0; k--) { size_t p = (size_t)rand() % (sizeof family - 1); if (rand() % 3) t[p] = "0123456789;:,=-TZ\r\n \\\"M"[rand() % 24]; else memmove(t + p, t + rand() % (sizeof family - 60), 40 < sizeof family - 1 - p ? 40 : sizeof family - 1 - p); }
        c = read_all(t, sizeof family - 1, 1000, &kept); on(c, at(2026, 1, 1), at(2027, 1, 1), NULL); ical_free(c);
    }
    free(t);
    puts("ical: ok");
    return 0;
}
