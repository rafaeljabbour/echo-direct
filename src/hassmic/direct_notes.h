/* What the AIs of direct mode know for good.  Asked for: "remember that my sister is called Anna", "when I say good morning, tell me the
 * weather".  Noticed: what an AI thought worth keeping of what the user said in a conversation, once it was over (proto_direct.c learn), while
 * the user has that switched on.  All of it goes along with every question, to whichever AI, so there is room for a page of it and no more.
 * All paired Echos know the same */
#ifndef DIRECT_NOTES_H
#define DIRECT_NOTES_H
#include "direct_buf.h"
#include "json.h"
#define NOTE_TEXT 200                       /* letters' bytes in one */
const char *notes_add(const char *text, int *number);   /* NULL, and its number (the old one where it is known already); or why not */
const char *notes_notice(const char *text, int replaces, int *number);      /* one noticed, in place of REPLACES, another noticed one (0: none).  NULL, or why not */
int  notes_learning(int on);                /* what is noticed is kept: 1, 0, -1 only asks */
int  notes_forget(int number);              /* 0: all.  How many went */
void notes_tell(struct buf *b);             /* for an AI's instructions; nothing where there are none */
void notes_put(struct buf *b);              /* [{number, text, noticed}] */
/* For the other Echos (direct_peers.c): what tells two memories apart; into B those of ours that LIST (of J, another's; -1 nothing) does not have, or has as
 * they were before, forgotten ones too, up to about MOST bytes, 0 all: how many; and another's taken over, where they are later than ours */
#define NOTES_SUM 17
void notes_sum(char out[NOTES_SUM]);
int  notes_give(struct buf *b, const struct json *j, int list, size_t most);
void notes_take(const struct json *j, int list);
#endif
