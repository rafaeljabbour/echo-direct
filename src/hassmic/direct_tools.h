/* What the AIs of direct mode can do beside talking: see direct_tools.c */
#ifndef DIRECT_TOOLS_H
#define DIRECT_TOOLS_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "direct_plans.h"
#include "direct_wire.h"
#include "json.h"

/* speech: "home" or "cloud" chosen by voice, NULL reads the state into OUT; 0, or -1: no such service is set up.  services: members of an object, how each did last */
struct tool_hooks { struct plans_hooks plans; int (*speech)(const char *where, char *out, size_t cap); void (*services)(struct buf *b); };
void tools_start(const struct tool_hooks *h);
/* Who has them: an AI that answers a question, one in a live conversation, another program (direct_serve.c);
 * and an AI that looks at a conversation that is over for what is worth keeping, which has only what is for that.  A few are not for all.  A routine (FOR_PLANNED) has
 * what a question has, but for what somebody there has to ask for */
enum tool_user { FOR_TURN = 1, FOR_LIVE = 2, FOR_PROGRAM = 4, FOR_LEARNING = 8, FOR_PLANNED = 16 };
/* What a question has read that strangers may have written: what a connected service or a calendar told.  from: the one connected service all
 * of it came from, as its tools' names begin; "" several, or something else */
struct outside { int any; char from[32]; };
void tools_list(struct buf *b, enum tool_style s, enum tool_user u);     /* U's, commas between: the inside of an array */
int  tools_replace(const char *name, enum tool_user u);  /* one of them does what a connected service's tool NAME does */
int  tools_have(const char *name, enum tool_user u);    /* NAME is among them */
const char *tools_aloud(enum item_kind kind, const char *text, int home);     /* somebody else has TEXT said here, once the Echo is free (plans_say): NULL, or why not */
/* runs NAME for U (0: one that was given no tools), LENT the connected services' tools or not, at HOME or not (direct_talk.h talk_may), with the arguments ARGS (token of an object
 * in J, -1 none): what the AI is told of it.  Only what tools_list and mcp_list gave them runs.  PLACE: where the Echo is, "" unknown.
 * L: the question's limit.  READ: what the question read before the AI asked for this (NULL nothing): after text from outside, what lasts
 * and what another connected service would do is refused, since the text may have asked for it and not the user.  What comes back: TOLD_OUTSIDE, what NAME told is
 * text from outside, of itself or because it was kept after such text (direct_talk.h talk_outside); ASKED_AFTER, it was asked for after such text, so what was asked may be the text's */
enum { TOLD_OUTSIDE = 1, ASKED_AFTER = 2 };
int  tools_run(const char *name, enum tool_user u, int lent, int home, const struct outside *read, const struct json *j, int args, const char *place, const struct limit *l, struct buf *out);
/* What a tool that only does something has done is known before it is done, so the AI can write its answer into the call itself, and need not be asked again what came
 * of it: that second question was half of the wait.  tools_list gives such a tool (the column `says`) one more argument for it, for a question's AI alone.  What the call of NAME has there, to be
 * freed, NULL: nothing.  It is for the user only where the tool TOLD that it did just that (direct_buf.h put_as_asked) */
char *tools_answer(const char *name, const struct json *j, int args);
int  tools_as_asked(const char *told);
void tools_read(struct outside *o, const char *name);   /* and what the tool NAME told */
/* The same for another Echo, whose user wants it done here; AFTER: its question had read text from outside.  -1: not a tool for that, 1: what it told is such text */
int  tools_run_asked(const char *name, const struct json *j, int args, int home, int after, const struct limit *l, struct buf *out);
/* Adds what was asked of NAME and what it TOLD to what the AI did for an answer: items of a
 * JSON array, {name, args, told}, commas between.  An AI that sees its earlier answers without them takes them for guesses.  OUTSIDE: what tools_run gave back,
 * marked "outside" and "after": the conversation keeps such text for its own question only (direct_talk.c talk_remember) */
void tools_did(struct buf *did, const char *name, const struct json *j, int args, const char *told, int outside);
#endif
