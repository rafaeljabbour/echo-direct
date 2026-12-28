/* What was said at this Echo in the last half hour, and the people's own words that wait to be looked through for what is worth keeping (direct_talk.c).
 * In memory only.  One lock for both, taken by each function here itself: a leaf, but for the notes' own.  Any thread may call them.
 * direct.h has what other files ask of it: direct_unlearn, direct_noticed */
#ifndef DIRECT_TALK_H
#define DIRECT_TALK_H
#include "ai.h"
#include "direct_buf.h"

/* What was said to an AI at home (SAID_HOME) goes to no service outside it: only where the one that would get it is at home too (TO_HOME).  The one rule for all
 * that is kept of a conversation: the turns here, the past conversations, what another Echo is told of it, a routine.  What was said to an AI in the cloud may go anywhere */
static inline int talk_may(int said_home, int to_home) { return !said_home || to_home; }

/* Words that an AI gives to be kept after it read text that strangers may have written carry that, and reading them again is reading such text.  The one rule for all
 * that keeps an AI's words: a list's item, the words of a reminder or a timer, a past conversation.  Each keeps one bit with them.  A tool finds
 * in its call (direct_call.h) whether it is asked AFTER such text, and keeps that; whoever hands kept words back to an AI sets the call's OUTSIDE by theirs.  What is typed
 * on the page has no AI's call behind it and is never marked */
int  talk_did_outside(const char *did);     /* DID (tools_did, NULL nothing) has a tool that told such text: its question's answer may be the text's */

/* A turn, in turns or live, is remembered once something was said or done for it.  DID: what was done (tools_did), NULL nothing; A: what was said, "" nothing;
 * HOME: it was said to an AI at home.  Of DID only what is no text from outside is kept, and of a tool asked for after such text only its name */
void talk_remember(const char *q, const char *did, const char *a, int home);
void talk_went_on(const char *was, const char *now);        /* the answer WAS of the newest turn that has it went on, and NOW is what was heard of it */
void talk_forget(void);                     /* all turns */
/* TALK from its start, for WAY's API: with EARLIER the last turns that an AI at HOME or not may have, then Q with how the speaker is NOW ("" nothing), and what was DONE for it already; what was done only
 * where the model takes TOOLS.  NOW is for this question alone: no turn keeps it.  Whether there are turns before Q */
int  begin_talk(struct buf *talk, const struct ai_way *way, int earlier, int home, int tools, const char *q, const char *now, const struct buf *done);
void put_turns(struct buf *b, int home);    /* the same turns as words for a live conversation's instructions */

void talks_to(const char *title);           /* the AI that somebody speaks with now: it will be the one to look through their words */
void learn_from(const char *q);             /* Q, somebody's own words, waits to be looked through, where the user wants that */
int  talk_unread(void), talk_over(void);              /* some wait; and for so long that the conversation is over */
/* An AI begins to look through them: a copy into WORDS, its title into NAME.  STOP is set when they are let go meanwhile (direct_unlearn), and ends it.
 * Then learn_done.  DONE: with the first N bytes of them, which go */
void learn_take(char *name, size_t cap, struct buf *words, volatile int *stop);
void learn_done(int done, size_t n);
#endif
