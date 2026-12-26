/* A calendar as programs share it (iCalendar, RFC 5545: the .ics behind a calendar's secret address), read piece by piece and asked
 * what is on.  Knows nothing of the network.  Zones are taken from the file itself, which has the rules of all it uses; only times
 * without one are the Echo's own. */
#ifndef ICAL_H
#define ICAL_H
#include <stddef.h>
struct ical;
struct ical_event { long long start, end; int all_day; const char *what, *where; };     /* unix time; all_day: midnights here, the END one is no longer in it */

struct ical *ical_new(long long from, long long to);    /* only what may fall between these is kept.  NULL: no memory; to be freed */
int  ical_feed(struct ical *c, const void *d, size_t n);        /* 0; -1: this is no calendar, or too much of one */
int  ical_done(struct ical *c);                         /* after the last piece: how many entries were kept, -1: not a whole calendar */
/* Each event that touches FROM to TO (not included), in no order, those that repeat once for each time; SEARCH: only with that in WHAT or WHERE, NULL all.
 * EACH nonzero: enough.  0; -1: not all of them, EACH had enough or it would take too long */
int  ical_each(struct ical *c, long long from, long long to, const char *search, int (*each)(void *arg, const struct ical_event *e), void *arg);
void ical_free(struct ical *c);
#endif
