/* What the programs that connected themselves have to tell at a glance, for the clock of an Echo with a screen: see direct_now.c */
#ifndef DIRECT_NOW_H
#define DIRECT_NOW_H
#include "direct_buf.h"
#include "json.h"
/* Any thread, no lock held */
void now_told(const char *by, const struct json *j, int params);      /* the program BY says what is so from now on: {"waits": [names], "works": [names], "names": [what somebody may say], "asked": [{"kind", "ago": seconds, "for": seconds more}]} */
int now_names(struct buf *b);              /* what somebody may call by name, as the programs that are there say (direct_known.h) */
void now_asked(struct buf *b);              /* a sentence for each thing that a program had asked aloud here and waits for (direct_tools.h tools_now): its kind, never its words */
void now_forget(const char *by);            /* it was away, so what it said before may no longer be true */
void now_show(void);                        /* the line as it is now: none of a program that waits at the Echo no more.  As often as you like */
#endif
