/* The tools of outside services ("connections", such as Home Assistant) for the AIs of direct mode: see direct_mcp.c */
#ifndef DIRECT_MCP_H
#define DIRECT_MCP_H
#include "direct_buf.h"
#include "direct_tools.h"
#include "json.h"

#define MCP_NEWEST "2026-07-28"             /* the kind without a greeting */
#define MCP_GREETED "2025-11-25"            /* the newest with one */
#define MCP_CONNS 4                 /* connections in state/direct.json */
#define MCP_OFF_MAX 64              /* tools switched off, of each */

/* CONF: state/direct.json, parsed: its "connections", taken over whenever one of these is called with it.  Each returns at
 * once but mcp_about.  Any thread, no lock held */
void mcp_fresh(const struct json *conf);            /* a question is coming: lists that are old are asked for in the background */
int  mcp_try(const struct json *conf, int n);       /* connection N's list now, in the background: mcp_status has the outcome.  -1: no such one, or still busy */
void mcp_tell(const struct json *conf, struct buf *b, int up, int some);     /* for an AI: the names of those that answer, or (UP 0) of those that failed and how, as items of an array that has SOME */
void mcp_status(const struct json *conf, struct buf *b);        /* the connections and their tools for the settings page, a JSON array; never a token */

/* One question of the worker's: what its AI is told of the services, "" without any (waits a moment for a list that is on its
 * way for the first time, never for a service that failed) */
void mcp_about(struct buf *b, const volatile int *stop);
/* Their tools, each with a comma before it, and what the AI that is given them needs to use them (free); NULL: there are none.  What a name meant in this list it means for as long as the AI
 * has it, whoever comes, goes or changes its tools meanwhile: mcp_run asks those that it was given for, and nobody else */
struct mcp_lent;
struct mcp_lent *mcp_list(struct buf *b, enum tool_style s);
/* What people may call by name there (direct_known.h): the services' titles, and what a tool of a program that connected itself (direct_held.h) lists for that in its "_meta" as
 * MCP_NAMES, an array of strings, 4 kB at most.  Not of any other service: a service that hears may take such a name for what was said when there was only noise, and it would count as the user's word */
#define MCP_NAMES "echo-direct/names"
int  mcp_names(struct buf *b);
/* Several programs that connected themselves (never another service) may lend the same tool: one user's computers.  The AIs get it once, if each marks it with this in its "_meta",
 * a string: the argument that says whose a call is, or "", and all are asked.  A value that the argument has in a program's list ("enum") is that program's; any other is
 * that of the program in whose words the Echo said it aloud (direct_held.h held_heard).  Where that leaves several, nobody guesses: the AI is told to ask, and says it with MCP_AT */
#define MCP_GOES "echo-direct/goes-by"
#define MCP_AT "at"
/* runs NAME of the list LENT (NULL: it was given none) as tools_run does: 1, or 2: it is of a program that shares tools with others (direct_call.h `outside`); -1: the words are the Echo's own; 0: it is no tool of theirs.
 * AFTER: the question has read text from outside, so what several share is closed: looked at here, as whose a tool is can change while one of them answers */
int  mcp_run(const char *name, const struct mcp_lent *lent, const struct json *j, int args, const struct limit *l, int after, struct buf *out);
unsigned mcp_version(void);                         /* another number after any change to what mcp_list gives */
#endif
