/* What the AIs of direct mode can do beside talking: see direct_tools.c */
#ifndef DIRECT_TOOLS_H
#define DIRECT_TOOLS_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"

/* say: speaks a reminder when the Echo is free (any thread; the text is copied).  speech: "home" or "cloud" chosen by
 * voice, NULL reads the state into OUT; 0, or -1: no such service is set up */
struct tool_hooks { void (*say)(const char *id, const char *text); int (*speech)(const char *where, char *out, size_t cap); };
void tools_start(const struct tool_hooks *h);
/* How an API wants a tool written: OpenAI's chat/completions, Claude's messages, OpenAI's Realtime, Gemini Live's functionDeclarations */
enum tool_style { TOOLS_CHAT, TOOLS_CLAUDE, TOOLS_REALTIME, TOOLS_GEMINI };
void tool_put(struct buf *b, enum tool_style s, const char *name, const char *about, const char *params);     /* ABOUT: a JSON string, PARAMS: JSON Schema */
void tools_list(struct buf *b, enum tool_style s);  /* all of them, commas between: the inside of an array */
/* runs NAME with the arguments ARGS (token of an object in J, -1 none): what the AI is told of it.  PLACE: where the
 * Echo is, "" unknown.  L: the question's limit */
void tools_run(const char *name, const struct json *j, int args, const char *place, const struct limit *l, struct buf *out);
/* Adds what was asked of NAME and what it TOLD, its beginning if it is long, to what the AI did for an answer: items of a
 * JSON array, {name, args, told}, commas between.  An AI that sees its earlier answers without them takes them for guesses */
void tools_did(struct buf *did, const char *name, const struct json *j, int args, const char *told);
/* The settings page's (web.c /api/direct), no lock held.  In Home Assistant mode there are none */
void tools_items(struct buf *b);                    /* the timers and reminders as a JSON array */
int  tools_cancel(int number);                      /* 0: all of them.  How many went */
void tools_now(struct buf *b);                      /* "It is Friday, 25 December 2026, 15:12 (EST)." */
#endif
