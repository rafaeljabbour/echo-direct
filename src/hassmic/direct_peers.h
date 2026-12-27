/* What the Echos of one network ask each other in direct mode: see direct_peers.c */
#ifndef DIRECT_PEERS_H
#define DIRECT_PEERS_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"

/* The other Echos' rooms and what they remember, looked at in the background: when an Echo came or went or something was remembered here, and, ASKED, when
 * that is a minute old */
void peers_fresh(int asked);
int  peers_names(struct buf *b);            /* the others there are now, as JSON strings with commas between: how many */
void peers_node(const char *name, char node[64]);       /* the Echo that peers_names calls NAME; another name stays */
/* TEXT, of an AI at HOME or not, said aloud at the Echo NAME, NULL: at all others.  What the AI is told of it, as JSON.  L: the question's limit */
#define PEERS_TEXT 300                      /* bytes */
void peers_say(const char *name, const char *text, int home, const struct limit *l, struct buf *b);
/* TOOL with the arguments ARGS (of J) done at the Echo NAME, for an AI at HOME or not; into B what it tells of it, or {"error"}.  SPEAKS: the version of the exchange that
 * the request needs, 0 any; an Echo of an earlier one is not asked: it would do something else.  2: days as a list, and one that is gone known by its mark.
 * 3: a repeat as a rule (direct_repeat.h).  4 (PEERS_SPEAK): cancel_timer for the next time alone, which one before it takes for all */
#define PEERS_SPEAK 4
void peers_tool(const char *name, const char *tool, const struct json *j, int args, int speaks, int home, const struct limit *l, struct buf *b);
/* The same at all others, all asked at the same time, for 4 s at most: into B a member ",<name>: what it tells" for each, {"error"} also for one that was there
 * within a day and is not now */
void peers_tool_all(const char *tool, const struct json *j, int args, int home, const struct limit *l, struct buf *b);
int  peers_known(void);                     /* how many others there are, or were within a day */
void peers_timers(struct buf *b);           /* what is set at each of them, for the settings page: [{"echo": its name, "timers": plans_items()}], or "why" there is no answer.  As long as peers_tool_all */
/* The Echos that heard the last wake word too; what was asked with it, done and answered here goes to them: the next question may be theirs.  HOME: it was said to an
 * AI at home, and theirs in the cloud do not get it */
#define PEERS 16
struct peers { int n; char node[PEERS][64]; };
void peers_heard(struct peers *near);
void peers_turn(const struct peers *near, const char *q, const char *did, const char *a, int home);
void peers_give(const char *settings, struct buf *b);  /* direct.json for all others, sealed; {"copied_to": [names], "not_copied_to": [{"echo", "why"}]} */
/* Another Echo's request (direct_page.c /api/direct-peer): 0, or -1: not from our network, or an old one.  KEEP saves the settings it sends (direct_take) */
int  peers_answer(const char *body, struct buf *out, int (*keep)(const char *json, char *err, size_t cap));
#endif
