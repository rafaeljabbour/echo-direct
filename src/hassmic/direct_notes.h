/* What the user wants the AIs of direct mode to know for good: "remember that my sister is called Anna", "when I say good morning, tell me the
 * weather".  All of it goes along with every question, to whichever AI, so there is room for a page of it and no more */
#ifndef DIRECT_NOTES_H
#define DIRECT_NOTES_H
#include "direct_buf.h"
#include "json.h"
#define NOTE_TEXT 200                       /* letters' bytes in one */
const char *notes_add(const char *text, int *number);   /* NULL, and its number (the old one where it is known already); or why not */
int  notes_forget(int number);              /* 0: all.  How many went */
void notes_tell(struct buf *b);             /* for an AI's instructions; nothing where there are none */
void notes_put(struct buf *b);              /* [{number, text}] */
void notes_take(const struct json *j, int list);        /* another Echo's notes_put(): those that are not here yet */
#endif
