/* What the AIs of direct mode know for good.  Asked for: "remember that my sister is called Anna", "when I say good morning, tell me the
 * weather".  Noticed: what an AI thought worth keeping of what the user said in a conversation, once it was over (proto_direct.c learn), while
 * the user has that switched on.  All of it goes along with every question, to whichever AI, so there is room for a page of it and no more.
 * All paired Echos know the same (direct_shared.h) */
#ifndef DIRECT_NOTES_H
#define DIRECT_NOTES_H
#include "direct_shared.h"
#define NOTE_TEXT ENTRY_TEXT
extern struct shared shared_notes;
const char *notes_add(const char *text, int *number);   /* NULL, and its number (the old one where it is known already); or why not */
const char *notes_notice(const char *text, int replaces, int *number);      /* one noticed, in place of REPLACES, another noticed one (0: none).  NULL, or why not */
int  notes_learning(int on);                /* what is noticed is kept: 1, 0, -1 only asks */
int  notes_forget(int number);              /* 0: all.  How many went */
#define NOTE_NUMBER 32
const char *notes_dialed(const char *s, char out[NOTE_NUMBER]);     /* a telephone number as it is dialed, from S on: what is written between its digits goes.  Where it ends */
int  notes_number(const char *number);      /* the user asked to have this telephone number remembered: digits, a + before them or not, however it is written there */
void notes_tell(struct buf *b);             /* for an AI's instructions; nothing where there are none */
void notes_put(struct buf *b);              /* [{number, text, noticed}] */
#endif
