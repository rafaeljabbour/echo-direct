/* How something planned comes again (src/hassmic/direct_repeat.c), under ASan: each rule by the days it comes on, in short months, leap years and when the clocks
 * change, what is refused, and that a rule written is read as the same one. */
#include <assert.h>
#include "../../src/hassmic/direct_repeat.c"

static time_t at(const char *s)
{
    struct tm tm = { .tm_isdst = -1 }; assert(sscanf(s, "%d-%d-%d %d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min) == 5);
    tm.tm_year -= 1900; tm.tm_mon--; return mktime(&tm);
}
static const char *text(const struct repeat *r) { static struct buf b; buf_free(&b); repeat_put(&b, r); return b.p ? b.p : ""; }
/* RULE begun at FIRST: the times that follow it, each asked for in the second in which the one before was due, are WANT; kept as KEPT (NULL: as it was given) */
static void comes(int line, const char *rule, const char *first, const char *want, const char *kept)
{
    struct repeat r, same; char was[REPEAT_MAX], got[400] = "", s[24]; time_t t = at(first); struct tm tm; const char *why = repeat_read(rule, &r); localtime_r(&t, &tm);
    if (why) { fprintf(stderr, "%d: %s\n", line, why); abort(); }
    repeat_from(&r, &tm); assert(repeat_on(&r, &tm)); int minute = tm.tm_hour * 60 + tm.tm_min;
    for (size_t n = 0; strlen(got) < strlen(want); n++) {
        t = repeat_next(&r, t, &minute, t, 0); if (t == (time_t)-1) { strcat(got, n ? ", over" : "over"); break; }
        localtime_r(&t, &tm); strftime(s, sizeof s, "%Y-%m-%d %H:%M", &tm); if (n) strcat(got, ", "); strcat(got, s);
    }
    if (strcmp(got, want) || strcmp(text(&r), kept ? kept : rule)) { fprintf(stderr, "%d: %s: %s, kept as %s\n", line, rule, got, text(&r)); abort(); }
    snprintf(was, sizeof was, "%s", text(&r)); assert(!repeat_read(was, &same) && !strcmp(text(&same), was));
}
#define COMES(...) comes(__LINE__, __VA_ARGS__)
static void refused(const char *rule, const char *word) { struct repeat r; const char *why = repeat_read(rule, &r); if (!why || !strstr(why, word)) { fprintf(stderr, "%s: %s\n", rule, why ? why : "taken"); abort(); } }

int main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset();
    /* the days of the week, as before; the clocks change on March 28, 2027 */
    COMES("FREQ=DAILY", "2027-03-26 02:30", "2027-03-27 02:30, 2027-03-28 03:30, 2027-03-29 02:30", NULL);
    COMES("FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR", "2027-01-07 07:00", "2027-01-08 07:00, 2027-01-11 07:00", NULL);
    COMES("FREQ=WEEKLY", "2027-01-07 07:00", "2027-01-14 07:00", "FREQ=WEEKLY;BYDAY=TH"); COMES("FREQ=DAILY;BYDAY=SA,SU", "2027-01-09 07:00", "2027-01-10 07:00, 2027-01-16 07:00", "FREQ=WEEKLY;BYDAY=SA,SU");
    /* every other week, over the end of a year; two days of the same week */
    COMES("FREQ=WEEKLY;INTERVAL=2;BYDAY=TU", "2026-12-22 19:00", "2027-01-05 19:00, 2027-01-19 19:00", NULL);
    COMES("FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,SU", "2027-01-04 19:00", "2027-01-10 19:00, 2027-01-18 19:00, 2027-01-24 19:00", NULL);
    COMES("FREQ=DAILY;INTERVAL=3", "2027-02-27 08:00", "2027-03-02 08:00, 2027-03-05 08:00", NULL);
    /* the 31st in a short month, and the 31st again after it; the first Monday, the last Friday, the second and fourth Tuesday */
    COMES("FREQ=MONTHLY;BYMONTHDAY=31", "2027-01-31 09:00", "2027-02-28 09:00, 2027-03-31 09:00, 2027-04-30 09:00", NULL); COMES("FREQ=MONTHLY", "2027-02-28 09:00", "2027-03-28 09:00", "FREQ=MONTHLY;BYMONTHDAY=28");
    COMES("FREQ=MONTHLY;BYMONTHDAY=-1", "2028-01-31 09:00", "2028-02-29 09:00, 2028-03-31 09:00", "FREQ=MONTHLY;BYMONTHDAY=31"); COMES("FREQ=MONTHLY;BYMONTHDAY=1,15", "2027-01-15 09:00", "2027-02-01 09:00, 2027-02-15 09:00", NULL);
    COMES("FREQ=MONTHLY;INTERVAL=3;BYMONTHDAY=1", "2027-01-01 09:00", "2027-04-01 09:00, 2027-07-01 09:00", NULL);
    COMES("FREQ=MONTHLY;BYDAY=1MO", "2027-01-04 09:00", "2027-02-01 09:00, 2027-03-01 09:00, 2027-04-05 09:00", NULL); COMES("FREQ=MONTHLY;BYDAY=-1FR", "2027-01-29 09:00", "2027-02-26 09:00, 2027-03-26 09:00, 2027-04-30 09:00", NULL);
    COMES("FREQ=MONTHLY;BYDAY=2TU,4TU", "2027-01-12 09:00", "2027-01-26 09:00, 2027-02-09 09:00", NULL);
    /* birthdays, February 29 too; Mother's Day */
    COMES("FREQ=YEARLY", "2027-05-03 09:00", "2028-05-03 09:00, 2029-05-03 09:00", "FREQ=YEARLY;BYMONTH=5;BYMONTHDAY=3");
    COMES("FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=29", "2027-02-28 09:00", "2028-02-29 09:00, 2029-02-28 09:00", NULL); COMES("FREQ=YEARLY;BYMONTH=5;BYDAY=2SU", "2027-05-09 09:00", "2028-05-14 09:00", NULL);
    /* hours: the same times on the clock when the clocks change, forward and back */
    COMES("FREQ=MINUTELY;INTERVAL=90;UNTIL=20270105T180000", "2027-01-05 13:30", "2027-01-05 15:00, 2027-01-05 16:30, 2027-01-05 18:00, over", NULL);
    COMES("FREQ=HOURLY;INTERVAL=8", "2027-03-27 14:00", "2027-03-27 22:00, 2027-03-28 06:00, 2027-03-28 14:00", NULL); COMES("FREQ=HOURLY;INTERVAL=8", "2027-10-30 14:00", "2027-10-30 22:00, 2027-10-31 06:00", NULL);
    COMES("FREQ=MINUTELY;INTERVAL=30", "2027-03-28 01:00", "2027-03-28 01:30, 2027-03-28 03:00, 2027-03-28 03:30, 2027-03-28 04:00", NULL);
    /* a time that comes twice, the night the clocks go back, is the first of the two, also right after a winter's time was reckoned: mktime alone takes either */
    struct repeat h; int m = 60; time_t was = at("2027-10-31 01:00"); assert(!repeat_read("FREQ=HOURLY", &h)); at("2027-12-01 12:00");
    assert(repeat_next(&h, was, &m, was, 0) == was + 3600 && m == 120);      /* 02:00 in summer time, an hour on */
    COMES("RRULE:FREQ=DAILY;UNTIL=20270106", "2027-01-05 23:00", "2027-01-06 23:00, over", "FREQ=DAILY;UNTIL=20270106T235900");
    /* the Echo was off for days, or for years: the next one that is still to come, in step */
    struct repeat r; int minute = 6 * 60; assert(!repeat_read("FREQ=HOURLY;INTERVAL=8", &r) && repeat_next(&r, at("2024-01-01 06:00"), &minute, at("2027-01-05 07:00"), 0) == at("2027-01-05 14:00") && minute == 14 * 60);
    minute = 19 * 60; assert(!repeat_read("FREQ=WEEKLY;INTERVAL=2;BYDAY=TU", &r) && repeat_next(&r, at("2026-12-22 19:00"), &minute, at("2027-01-06 00:00"), 0) == at("2027-01-19 19:00"));
    /* the first day that fits, whatever week it is */
    assert(repeat_next(&r, at("2026-12-23 19:00"), &minute, at("2026-12-23 12:00"), 1) == at("2026-12-29 19:00"));
    /* a slip would talk for ever */
    refused("FREQ=MINUTELY", "30 minutes"); refused("FREQ=MINUTELY;INTERVAL=29", "30 minutes"); refused("FREQ=SECONDLY", "FREQ is"); refused("FREQ=MINUTELY;INTERVAL=0", "INTERVAL"); refused("FREQ=DAILY;INTERVAL=99999999999", "INTERVAL");
    refused("FREQ=DAILY;BYHOUR=8,20", "one for each"); refused("FREQ=DAILY;COUNT=5", "UNTIL"); refused("FREQ=DAILY;UNTIL=20270105T180000Z", "without Z"); refused("FREQ=DAILY;UNTIL=soon", "UNTIL"); refused("FREQ=DAILY;UNTIL=20271305", "UNTIL");
    refused("FREQ=MONTHLY;BYDAY=MO", "1MO"); refused("FREQ=MONTHLY;BYDAY=1MO,3TU", "BYDAY"); refused("FREQ=MONTHLY;BYDAY=6MO", "BYDAY"); refused("FREQ=WEEKLY;BYDAY=XX", "BYDAY"); refused("FREQ=WEEKLY;BYDAY=", "BYDAY"); refused("FREQ=WEEKLY;BYDAY=1MO", "together");
    refused("FREQ=YEARLY;BYDAY=1MO", "BYMONTH"); refused("FREQ=MONTHLY;BYMONTHDAY=32", "BYMONTHDAY"); refused("FREQ=HOURLY;BYDAY=MO", "together"); refused("weekly", "RRULE"); refused("", "FREQ is"); refused("BYDAY=MO", "FREQ is");
    char many[2 * REPEAT_MAX]; memset(many, ';', sizeof many - 1); many[sizeof many - 1] = 0; refused(many, "long");
    puts("ok"); return 0;
}
