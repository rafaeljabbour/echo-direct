/* What was asked and answered in direct mode in the last weeks, for "what was that restaurant you told me about yesterday?".  The user
 * can switch it off.  It stays on this Echo: an AI gets of it only what it looks up for a question */
#ifndef DIRECT_PAST_H
#define DIRECT_PAST_H
#include "direct_buf.h"
#include "json.h"
int  past_on(void);
int  past_switch(int on);                   /* off: all of it is deleted.  0, or -1: it could not be saved */
void past_add(const char *q, const char *a);        /* nothing while it is off, or while the time is not known */
int  past_forget(void);                     /* all of it.  0, or -1 */
void past_put(struct buf *b);               /* {on, count} for the settings page */
void past_tool(const struct json *j, int args, struct buf *b);
#endif
