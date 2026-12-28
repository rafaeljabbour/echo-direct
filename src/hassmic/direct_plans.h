/* What has a time in direct mode, and what the Echo says by itself: see direct_plans.c */
#ifndef DIRECT_PLANS_H
#define DIRECT_PLANS_H
#include <time.h>
#include "direct_call.h"
/* due: something waits to be said (plans_next); called again and again as long as it does.  voice: TEXT as sound, with the usual voice; it takes its time, -1: there
 * is none.  first: that sound is said before what rings now, or in its middle; -1: the Echo is busy.  No core_lock held for any */
struct plans_hooks { void (*due)(void); int (*voice)(const char *text, struct buf *pcm); int (*first)(const struct buf *pcm); };
void plans_start(const struct plans_hooks *h);
/* What the Echo says by itself once it is free: one queue, any thread, core_lock not held.  A reminder comes by its time, and is in
 * state/ until it was said, or, if the user wants that, until they say that it is done; so does a routine, which is not said but asked of the usual AI, whose answer is said; an alarm rings, and is said only when it was missed; an alert (said twice; rings when there is no voice), a note, what another Echo announces and what a
 * program has said are said first, and a restart forgets them.  What was said or rang can be asked for later (past_aside) */
enum item_kind { ITEM_TIMER, ITEM_REMINDER, ITEM_ROUTINE, ITEM_ALARM, ITEM_ALERT, ITEM_NOTE, ITEM_ANNOUNCED, ITEM_PROGRAM };      /* (the first four as numbers in state/) */
void plans_say(enum item_kind kind, const char *text, int home, int outside);      /* HOME: an AI at home gave the words; OUTSIDE: after text from outside, or a program did (direct_call.h) */
int  plans_next(char *words, size_t cap, enum item_kind *kind, int *home);      /* what is to be said (a routine: asked) now: its number, 0 nothing.  It stays until plans_said.  *HOME: its words come from an AI at home */
enum plans_end { PLANS_MUTE, PLANS_SAID, PLANS_LEFT };
/* It was SAID, a routine: carried out.  MUTE: there is no voice, so it rings, and a reminder stays until one says it.  LEFT: a routine was not carried out, or not all of it, and
 * nobody was told yet: it stays, and that is said once there is a voice and no do not disturb */
void plans_said(int number, enum plans_end how);
/* The tools of the AIs.  plans_reminder: or a routine, which is for an AI at home where one gave its words; plans_change: the time, days or words of one that is there */
tool_fn plans_timer, plans_reminder, plans_alarm, plans_change, plans_list, plans_ringing, plans_cancel_tool;
/* The settings page's (direct_page.c /api/direct), no lock held.  In Home Assistant mode there are none */
void plans_items(struct buf *b);                    /* all that has a time, as a JSON array */
int  plans_page(const char *args, char *err, size_t cap);       /* the settings page sets one: ARGS as an AI gives them to set_reminder, with "alarm": true to set_alarm, with "number" to change_timer.  -1: why not */
int  plans_cancel(int number);                      /* 0: all of them.  How many went */
#define PLANS_SNOOZE_MIN 9                          /* as clock radios have it since the 1950s */
int  plans_ring(int minutes, time_t *then);         /* all that rings here stops; MINUTES: it rings again so much later, THEN.  How many there were */
/* Until when something is to be, for a tool with "at" and "seconds" as set_reminder has them: *UNTIL, 0 where A gives neither, and in *ASKED whether that is just what
 * was asked for (direct_call.h as_asked); *AWHILE: it was a length of time.  NULL, or why not.  plans_when: a time as the AIs are told it */
const char *plans_until(const struct json *j, int a, time_t *until, int *awhile, int *asked);
void plans_when(struct buf *b, time_t t);
void plans_clock(struct buf *b, time_t t);          /* the same in a sentence: "08:00", with its day where that is not within a day */
void plans_tell(struct buf *b);                     /* what rings now, in a few words without a name (direct_tools.h tools_now): what the tool "ringing" is for */
void plans_now(struct buf *b);                      /* "It is Friday, 25 December 2026, 15:12 (EST)." */
#endif
