/* Internet radio and podcasts in direct mode.  See direct_radio.c.  No lock held for any of these */
#ifndef DIRECT_RADIO_H
#define DIRECT_RADIO_H
#include "direct_call.h"
#include "direct_player.h"

void radio_home(char cc[3], char *town, size_t cap);        /* where the Echo is, as the AI page has it: the country of its time zone ("" not known) and the town */
void radio_begin(void);                     /* direct mode starts: the player (asleep until a station is asked for) */
int  radio_names(struct buf *b);            /* what the favourite stations are called (direct_known.h) */
int  radio_now(struct buf *b);              /* what the player plays, as members of a JSON object; 0: nothing */
int  radio_tell(struct buf *b);             /* the same in a few words without a name (direct_tools.h tools_now), none for an alarm's: that rings */
tool_fn radio_tool;                         /* the AIs' tool "radio" (direct_tools.c) */
/* An alarm's station (direct_plans.c): found by WORDS when the alarm is set, 0 or why not; kept with it as JSON, and read again (1: it is one); played when
 * the alarm rings, for as long as it does and plays (core_ring_music).  radio_wake does not wait, so any lock but the player's may be held */
const char *radio_find(const char *words, const struct limit *l, struct tune *s);
void radio_put(struct buf *b, const struct tune *s);
int  radio_get(const struct json *j, int t, struct tune *s);
void radio_wake(const struct tune *s);
/* The settings page's (direct_page.c /api/direct-radio): what plays, the favourites and the last search */
void radio_page(struct buf *b);
int  radio_page_do(const char *what, char *err, size_t cap);        /* one request, as direct_page.c lists them: 0, or -1 and why */
#endif
