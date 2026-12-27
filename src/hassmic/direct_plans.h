/* What has a time in direct mode, and what the Echo says by itself: see direct_plans.c */
#ifndef DIRECT_PLANS_H
#define DIRECT_PLANS_H
#include <time.h>
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"
/* due: something waits to be said (plans_next); called again and again as long as it does.  voice: TEXT as sound, with the usual voice; it takes its time, -1: there
 * is none.  first: that sound is said before what rings now, or in its middle; -1: the Echo is busy.  No core_lock held for any */
struct plans_hooks { void (*due)(void); int (*voice)(const char *text, struct buf *pcm); int (*first)(const struct buf *pcm); };
void plans_start(const struct plans_hooks *h);
/* What the Echo says by itself once it is free: one queue, any thread, core_lock not held.  A reminder comes by its time, and is in
 * state/ until it was said; so does a routine, which is not said but asked of the usual AI, whose answer is said; an alarm rings, and is said only when it was missed; an alert (said twice; rings when there is no voice), a note, what another Echo announces and what a
 * program has said are said first, and a restart forgets them.  What was said or rang can be asked for later (past_aside) */
enum item_kind { ITEM_TIMER, ITEM_REMINDER, ITEM_ROUTINE, ITEM_ALARM, ITEM_ALERT, ITEM_NOTE, ITEM_ANNOUNCED, ITEM_PROGRAM };      /* (the first four as numbers in state/) */
void plans_say(enum item_kind kind, const char *text, int home);      /* HOME: an AI at home gave the words; talk_outside() of this thread holds for them */
int  plans_next(char *words, size_t cap, enum item_kind *kind, int *home);      /* what is to be said (a routine: asked) now: its number, 0 nothing.  It stays until plans_said.  *HOME: its words come from an AI at home */
void plans_said(int number, int aloud);             /* it was; not ALOUD: there is no voice, so it rings, and a reminder stays until one says it */
/* The tools of the AIs: the arguments A of J, what came of it into B as JSON.  HOME: the AI that gives the words is at home, and a routine of them is for such a one */
void plans_timer(const struct json *j, int a, struct buf *b);
void plans_reminder(const struct json *j, int a, int home, struct buf *b);       /* or a routine */
void plans_alarm(const struct json *j, int a, const struct limit *l, struct buf *b);
void plans_change(const struct json *j, int a, int home, struct buf *b);     /* one that is there: its time, days or words */
void plans_list(struct buf *b);
void plans_ringing(const struct json *j, int a, struct buf *b);
void plans_cancel_tool(const struct json *j, int a, struct buf *b);
/* The settings page's (direct_page.c /api/direct), no lock held.  In Home Assistant mode there are none */
void plans_items(struct buf *b);                    /* all that has a time, as a JSON array */
int  plans_page(const char *args, char *err, size_t cap);       /* the settings page sets one: ARGS as an AI gives them to set_reminder, with "alarm": true to set_alarm, with "number" to change_timer.  -1: why not */
int  plans_cancel(int number);                      /* 0: all of them.  How many went */
#define PLANS_SNOOZE_MIN 9                          /* as clock radios have it since the 1950s */
int  plans_ring(int minutes, time_t *then);         /* all that rings here stops; MINUTES: it rings again so much later, THEN.  How many there were */
void plans_now(struct buf *b);                      /* "It is Friday, 25 December 2026, 15:12 (EST)." */
#endif
