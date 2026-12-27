/* What was asked and answered in direct mode in the last weeks, for "what was that restaurant you told me about yesterday?".  The user
 * can switch it off.  It stays on this Echo: an AI gets of it only what it looks up for a question, and one in the cloud nothing that was said to an AI at home (talk_may) */
#ifndef DIRECT_PAST_H
#define DIRECT_PAST_H
#include "direct_call.h"
int  past_on(void);
int  past_switch(int on);                   /* off: all of it is deleted.  0, or -1: it could not be saved */
void past_add(const char *q, const char *a, int home, int outside);      /* nothing while it is off, or while the time is not known.  HOME: said to an AI at home; OUTSIDE: its question read text from outside, so A may be that text's (direct_talk.h) */
/* What the Echo said or rang for by itself, for "what was that?" and "what did I miss?": the last ten, for a day, in memory alone.  KIND: a constant, such as "reminder"; TEXT:
 * "" for a timer without a name; MORE: members to go with it, as ,"name":value, NULL none; HOME, OUTSIDE: as past_add.  Nothing while it is off, and past_forget has these go too */
void past_aside(const char *kind, const char *text, const char *more, int home, int outside);
int  past_forget(void);                     /* all of it.  0, or -1 */
void past_put(struct buf *b);               /* {on, count} for the settings page */
tool_fn past_tool;                          /* the tool "past_conversations" */
#endif
