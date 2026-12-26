/* How much each AI was used this month, for the Overview: what a bill of its service comes from.  Counts only, no words */
#ifndef DIRECT_USAGE_H
#define DIRECT_USAGE_H
struct buf;
void usage_add(const char *name, int questions, long live_s);   /* NAME: the AI, as shown.  Not counted while the clock is not set */
void usage_put(struct buf *b);  /* [{name, questions, live_s}], the most used first; [] in a month without any */
#endif
