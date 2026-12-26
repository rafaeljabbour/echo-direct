/* The user's calendars for the AIs of direct mode, read only: each is the secret address that Google, Outlook, iCloud and others give a
 * calendar for other programs (iCalendar, ical.c).  Whoever has it can read the calendar, so it is kept as a key is and never shown again */
#ifndef DIRECT_CALENDAR_H
#define DIRECT_CALENDAR_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"
int  calendars(void);                       /* how many there are */
int  calendar_add(const char *json, char *why, size_t cap);     /* {title, url}, read once before it is kept.  0; -1 and why not */
int  calendar_remove(const char *title);    /* 0, -1: there is none */
int  calendar_try(int i);                   /* the I-th is read now: calendars_put() has the outcome.  -1: there is none */
void calendars_put(struct buf *b);          /* [{title, host, goes_to: the server, said: what went wrong last, ""}] for the settings page */
void calendars_give(struct buf *b);         /* [{title, url}] for another Echo of the user's */
void calendars_take(const struct json *j, int list);        /* that of another Echo: a new title is added, one that is here gets its address */
void calendar_tool(const struct json *j, int args, const struct limit *l, struct buf *b);
#endif
