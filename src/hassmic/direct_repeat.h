/* How something planned comes again: the part of a calendar's rule (RFC 5545, RRULE) that a home needs.  It is told so by the AIs, kept so in state/, and shown so to the page */
#ifndef DIRECT_REPEAT_H
#define DIRECT_REPEAT_H
#include <time.h>
#include "direct_buf.h"
#define EVERY_DAY 127
#define WORK_DAYS 62
#define REPEAT_LEAST_MIN 30         /* asked for more often it is refused: a slip would talk every few minutes for ever */
#define REPEAT_MAX 240              /* a rule as text; one that is asked for is REPEAT_ASKED at most, which leaves room for what is added to it */
#define REPEAT_ASKED 160
/* Every so many (EVERY) UNITs from the last time on.  WEEKS: on DAYS, a bit each, as tm_wday.  MONTHS (a year is twelve, with its MONTH, else 0): on DATES, a bit each, the last day of a
 * shorter month standing in; or, with NTH, on the first (bit 1) to fifth of DAYS, bit 0 the last.  UNTIL: none after it, 0 for ever */
struct repeat { enum { REPEAT_ONCE, REPEAT_MINUTES, REPEAT_DAYS, REPEAT_WEEKS, REPEAT_MONTHS } unit; int every, days, nth, month; unsigned dates; time_t until; };
const char *repeat_read(const char *rule, struct repeat *r);        /* NULL, or why not: a sentence for an AI */
void repeat_from(struct repeat *r, const struct tm *first);         /* what the rule left to its first time: that one's weekday, date, month */
int  repeat_on(const struct repeat *r, const struct tm *day);       /* a day it may come on */
int  repeat_weekly(const struct repeat *r);                         /* no more to it than its DAYS */
/* The next time after NOW of what came at DUE, at MINUTE of the day: the same time of day also when the clocks change.  ANY: the first day that fits, DUE's own too, not
 * counted from DUE.  (time_t)-1: there is none.  MINUTE goes on with a rule in minutes */
time_t repeat_next(const struct repeat *r, time_t due, int *minute, time_t now, int any);
int  repeat_month_days(int year, int mon);                           /* MON from 0 */
void repeat_put(struct buf *b, const struct repeat *r);             /* the rule as text; nothing for once */
#endif
