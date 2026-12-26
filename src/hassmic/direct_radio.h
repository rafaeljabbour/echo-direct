/* Internet radio and podcasts in direct mode.  See direct_radio.c.  No lock held for any of these */
#ifndef DIRECT_RADIO_H
#define DIRECT_RADIO_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"

void radio_begin(void);                     /* direct mode starts: the player (asleep until a station is asked for) */
/* the AIs' tool "radio" (direct_tools.c): the arguments A of J, what came of it into B as JSON.  L: the question's limit */
void radio_tool(const struct json *j, int a, const struct limit *l, struct buf *b);
/* The settings page's (web.c /api/direct-radio): what plays, the favourites and the last search */
void radio_page(struct buf *b);
int  radio_page_do(const char *what, char *err, size_t cap);        /* one request, as web.c lists them: 0, or -1 and why */
#endif
