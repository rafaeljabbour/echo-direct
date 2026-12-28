/* One use of a tool of direct mode: what every tool is given.  Its row in direct_tools.c says who may have it */
#ifndef DIRECT_CALL_H
#define DIRECT_CALL_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"
/* The answer goes over into a live conversation (start_conversation): with the AI of the route TO, 0 no; TOPIC: the user said more than that they want one, so it hears their words */
struct goes_live { int to, topic; };
struct mcp_lent;
struct tool_call {
    const struct json *j; int a;            /* its arguments: the token A of J */
    int home;                               /* the AI that asks is at home (direct_talk.h talk_may) */
    int after;                              /* it asks after its question read text from outside, or is a program: so what is asked may not be the user's words, and what is kept of them carries that (direct_talk.h) */
    const struct mcp_lent *lent;            /* the connected services' tools as the AI that asks was given them (direct_mcp.h), NULL none */
    const char *place;                      /* where the Echo is, "" unknown */
    const struct limit *l;                  /* the question's */
    struct buf *b;                          /* what came of it goes in here, as JSON */
    /* What the tool says of it.  outside: what it told is text from outside, of itself or because it was kept AFTER such text.  from: the one connection that it is of, by the number that no other ever has (direct_mcp.c); 0: the Echo's own, or several share the tool.  as_asked: it did just what it was asked, and nothing in B is news to whoever knows what was asked (direct_tools.h tools_answer) */
    int outside, as_asked; unsigned from;
    int failed;                             /* a part of it was not done, where what it told is no error as a whole (direct_tools.h tools_steps) */
    struct goes_live live;
};
typedef void tool_fn(struct tool_call *c);
#endif
