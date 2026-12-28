/* How something planned comes again: see direct_repeat.h */
#include "direct_repeat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "clock.h"

static const char names[7][3] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
int repeat_month_days(int year, int mon) { static const char n[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; return n[mon] + (mon == 1 && (year % 4 == 0 && (year % 100 || year % 400 == 0))); }

/* The whole number S is, sign and all; 0: it is none */
static int number(const char *s) { char *e; long n = strtol(s, &e, 10); return *s && !*e && n > -10000 && n < 10000 ? (int)n : 0; }
/* BYDAY's list V: weekdays, or the first, second, last of one or more.  0, or -1 */
static int by_day(char *v, struct repeat *r)
{
    int n = 0, bare = 0; char *save, *d;
    for (d = strtok_r(v, ",", &save); d; d = strtok_r(NULL, ",", &save), n++) {
        size_t len = strlen(d); int k = 0, which = 0;
        if (len < 2) return -1;
        while (k < 7 && strcasecmp(d + len - 2, names[k])) k++;
        if (k == 7) return -1;
        d[len - 2] = 0; if (*d && (!(which = number(d)) || which < -1 || which > 5)) return -1;
        r->days |= 1 << k; if (which) r->nth |= which < 0 ? 1 : 1 << which; else bare = 1;
    }
    /* every one of the days on every one of the places, or it is more than is kept */
    return !n || (r->nth && (bare || __builtin_popcount((unsigned)r->days) * __builtin_popcount((unsigned)r->nth) != n)) ? -1 : 0;
}
static int by_date(char *v, struct repeat *r)
{
    char *save, *d;
    for (d = strtok_r(v, ",", &save); d; d = strtok_r(NULL, ",", &save)) { int n = number(d); if (n == -1) n = 31; if (n < 1 || n > 31) return -1; r->dates |= 1u << n; }
    return r->dates ? 0 : -1;
}
static int until(const char *v, struct repeat *r)
{
    struct tm tm = { .tm_hour = 23, .tm_min = 59, .tm_isdst = -1 }; int end = 0, y; size_t n = strlen(v);
    if (!((n == 8 && sscanf(v, "%4d%2d%2d%n", &y, &tm.tm_mon, &tm.tm_mday, &end) == 3) ||
          (n == 15 && sscanf(v, "%4d%2d%2dT%2d%2d%2d%n", &y, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec, &end) == 6)) || (size_t)end != n ||
        y < 2020 || y > 2037 || tm.tm_mon < 1 || tm.tm_mon > 12 || tm.tm_mday < 1 || tm.tm_mday > 31 || tm.tm_hour < 0 || tm.tm_hour > 23 || tm.tm_min < 0 || tm.tm_min > 59 || tm.tm_sec < 0 || tm.tm_sec > 60) return -1;
    tm.tm_year = y - 1900; tm.tm_mon--; tzset(); r->until = mktime(&tm);
    return r->until > 0 ? 0 : -1;
}
const char *repeat_read(const char *rule, struct repeat *r)
{
    static const char *const freqs[] = { "MINUTELY", "HOURLY", "DAILY", "WEEKLY", "MONTHLY", "YEARLY" };
    char s[REPEAT_MAX], *save, *p; int freq = -1; struct repeat n = { .every = 1 };
    if (!strncasecmp(rule, "RRULE:", 6)) rule += 6;
    if (strlen(rule) >= sizeof s) return "repeat is too long";
    snprintf(s, sizeof s, "%s", rule);
    for (p = strtok_r(s, ";", &save); p; p = strtok_r(NULL, ";", &save)) {
        char *v = strchr(p, '='); if (!v) return "repeat is a calendar's RRULE, such as FREQ=WEEKLY;BYDAY=MO";
        *v++ = 0;
        if (!strcasecmp(p, "FREQ")) { for (freq = 5; freq >= 0 && strcasecmp(v, freqs[freq]); freq--) ; }
        else if (!strcasecmp(p, "INTERVAL")) { if ((n.every = number(v)) < 1) return "INTERVAL is a number from 1 on"; }
        else if (!strcasecmp(p, "BYDAY")) { if (by_day(v, &n)) return "BYDAY is days such as MO,WE, or for a month 1MO, 2TU,4TU or -1FR"; }
        else if (!strcasecmp(p, "BYMONTHDAY")) { if (by_date(v, &n)) return "BYMONTHDAY is 1 to 31, or -1 for the last day"; }
        else if (!strcasecmp(p, "BYMONTH")) { if ((n.month = number(v)) < 1 || n.month > 12) return "BYMONTH is one month, 1 to 12"; }
        else if (!strcasecmp(p, "UNTIL")) { if (until(v, &n)) return "UNTIL is local time, 20270131 or 20270131T180000, without Z, 2037 at the latest"; }
        else if (strcasecmp(p, "WKST")) return "repeat takes FREQ, INTERVAL, BYDAY, BYMONTHDAY, BYMONTH and UNTIL only. The time of day is that of at: for more than one in a day set one for each. For a number of times give UNTIL";
    }
    if (freq < 0) return "FREQ is MINUTELY, HOURLY, DAILY, WEEKLY, MONTHLY or YEARLY";
    if ((n.month && freq != 5) || (n.dates && (freq < 4 || n.nth)) || (n.nth && freq < 4) || (n.days && !n.nth && (freq > 3 || freq < 2 || (freq == 2 && n.every > 1))))
        return "these parts do not go together: BYDAY=MO,WE is for WEEKLY; BYDAY=1MO or BYMONTHDAY for MONTHLY and YEARLY; BYMONTH for YEARLY";
    if (freq == 5 && n.nth && !n.month) return "name the month as well: BYMONTH";
    if (freq == 2 && n.every == 1) { freq = 3; if (!n.days) n.days = EVERY_DAY; }
    n.unit = freq < 2 ? REPEAT_MINUTES : freq == 2 ? REPEAT_DAYS : freq == 3 ? REPEAT_WEEKS : REPEAT_MONTHS;
    if (freq == 1) n.every *= 60; else if (freq == 5) { n.every *= 12; if (!n.month) n.month = -1; }
    if (n.unit == REPEAT_MINUTES && n.every < REPEAT_LEAST_MIN) return "every 30 minutes is the most often: say so";
    *r = n;
    return NULL;
}
void repeat_from(struct repeat *r, const struct tm *first)
{
    if (r->unit == REPEAT_WEEKS && !r->days) r->days = 1 << first->tm_wday;
    if (r->unit == REPEAT_MONTHS && !r->dates && !r->nth) r->dates = 1u << first->tm_mday;
    if (r->month < 0) r->month = first->tm_mon + 1;
}
int repeat_weekly(const struct repeat *r) { return r->unit == REPEAT_WEEKS && r->every == 1 && !r->until; }

/* Y the year itself, MON from 0 */
static int fits(const struct repeat *r, int y, int mon, int mday, int wday)
{
    const int last = repeat_month_days(y, mon);
    if (r->unit == REPEAT_WEEKS) return r->days >> wday & 1;
    if (r->unit != REPEAT_MONTHS) return 1;
    if (r->month && r->month != mon + 1) return 0;
    if (r->nth) return (r->days >> wday & 1) && ((r->nth >> ((mday - 1) / 7 + 1) & 1) || ((r->nth & 1) && mday + 7 > last));
    return (r->dates >> mday & 1) || (mday == last && r->dates >> mday >> 1);
}
int repeat_on(const struct repeat *r, const struct tm *t) { return fits(r, t->tm_year + 1900, t->tm_mon, t->tm_mday, t->tm_wday); }

/* The moment the clock on the wall shows TM (its tm_isdst is not looked at).  Of a time that comes twice, the night the clocks go back, the first
 * (RFC 5545 3.3.5): mktime alone takes either, by what it was asked before.  One the clocks skip is past the gap, as mktime has it */
static time_t wall_time(struct tm tm)
{
    tm.tm_isdst = -1; const time_t t = mktime(&tm);             /* (TM is now as the clock shows T) */
    for (int back = 3600; t != (time_t)-1 && back >= 1800; back -= 1800) {
        const time_t first = t - back; struct tm was; localtime_r(&first, &was);
        if (was.tm_hour == tm.tm_hour && was.tm_min == tm.tm_min) return first;
    }
    return t;
}
time_t repeat_next(const struct repeat *r, time_t due, int *minute, time_t now, int any)
{
    struct tm from; time_t t = (time_t)-1; int y, mon, mday; local_time(due, &from); y = from.tm_year + 1900; mon = from.tm_mon; mday = from.tm_mday;
    if (r->unit == REPEAT_MINUTES) {        /* by the clock on the wall: every eight hours is six, two and ten in summer and in winter */
        long long k = now > due ? (long long)(now - due) / 60 / r->every - 180 / r->every - 1 : 0;
        for (int i = 0; i < 1000; i++) {
            if (++k < 1) k = 1;
            long long m = *minute + k * r->every; struct tm tm = { .tm_year = from.tm_year, .tm_mon = mon, .tm_mday = mday + (int)(m / 1440), .tm_hour = (int)(m % 1440 / 60), .tm_min = (int)(m % 60) };
            if ((t = wall_time(tm)) > now) { if (!r->until || t <= r->until) { *minute = (int)(m % 1440); return t; } break; }
        }
        return (time_t)-1;
    }
    for (int d = 0; r->unit && d < 40000; d++) {
        const int wday = (from.tm_wday + d) % 7, passed = r->unit == REPEAT_DAYS ? d : r->unit == REPEAT_WEEKS ? ((from.tm_wday + 6) % 7 + d) / 7 : (y - from.tm_year - 1900) * 12 + mon - from.tm_mon;
        if ((any || (d && passed % r->every == 0)) && fits(r, y, mon, mday, wday)) {
            struct tm tm = { .tm_year = y - 1900, .tm_mon = mon, .tm_mday = mday, .tm_hour = *minute / 60, .tm_min = *minute % 60 };
            if ((t = wall_time(tm)) > now) return !r->until || t <= r->until ? t : (time_t)-1;
        }
        if (++mday > repeat_month_days(y, mon)) { mday = 1; if (++mon == 12) { mon = 0; y++; } }
    }
    return (time_t)-1;
}
void repeat_put(struct buf *b, const struct repeat *r)
{
    const int year = r->month != 0, hours = r->every % 60 == 0, every = year ? r->every / 12 : r->unit == REPEAT_MINUTES && hours ? r->every / 60 : r->every, daily = r->unit == REPEAT_WEEKS && r->days == EVERY_DAY && r->every == 1;
    int n = 0; if (!r->unit) return;
    putf(b, "FREQ=%s", r->unit == REPEAT_MINUTES ? hours ? "HOURLY" : "MINUTELY" : r->unit == REPEAT_DAYS || daily ? "DAILY" : r->unit == REPEAT_WEEKS ? "WEEKLY" : year ? "YEARLY" : "MONTHLY");
    if (every > 1) putf(b, ";INTERVAL=%d", every);
    if (year) putf(b, ";BYMONTH=%d", r->month);
    if (r->days && !daily) for (int w = r->nth ? 1 : 0; w < (r->nth ? 7 : 1); w++) if (!r->nth || r->nth >> w % 6 & 1) for (int d = 1; d <= 7; d++) if (r->days >> d % 7 & 1) {
        puts_(b, n++ ? "," : ";BYDAY="); if (w) putf(b, "%d", w == 6 ? -1 : w); puts_(b, names[d % 7]);       /* Monday first; the last of them last */
    }
    for (int d = 1; d <= 31; d++) if (r->dates >> d & 1) putf(b, "%s%d", n++ ? "," : ";BYMONTHDAY=", d);
    if (r->until) { struct tm tm; char s[24]; local_time(r->until, &tm); strftime(s, sizeof s, "%Y%m%dT%H%M%S", &tm); puts_(b, ";UNTIL="); puts_(b, s); }
}
