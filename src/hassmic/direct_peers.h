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
/* TEXT said aloud at the Echo NAME, NULL: at all others.  What the AI is told of it, as JSON.  L: the question's limit */
#define PEERS_TEXT 300                      /* bytes */
void peers_say(const char *name, const char *text, const struct limit *l, struct buf *b);
/* TOOL with the arguments ARGS (of J) done at the Echo NAME; into B what it tells of it, or {"error"} */
void peers_tool(const char *name, const char *tool, const struct json *j, int args, const struct limit *l, struct buf *b);
/* The same at all others, at the same time as it was made here: into B a member ",<name>: what it tells" for each */
void peers_tool_all(const char *tool, const struct json *j, int args, const struct limit *l, struct buf *b);
/* What was just asked, done and answered here, for the Echos that heard the wake word too: the next question may be theirs */
void peers_turn(const char *q, const char *did, const char *a);
void peers_give(const char *settings, struct buf *b);  /* direct.json for all others, sealed; {"copied_to": [names], "not_copied_to": [{"echo", "why"}]} */
int  peers_answer(const char *body, struct buf *out);   /* another Echo's request (web.c /api/direct-peer): 0, or -1: not from our network, or an old one */
#endif
