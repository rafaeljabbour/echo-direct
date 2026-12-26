/* What the AIs of direct mode can do beside talking: see direct_tools.c */
#ifndef DIRECT_TOOLS_H
#define DIRECT_TOOLS_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"
#include <time.h>

/* due: something waits to be said (tools_next); called again and again as long as it does.  speech: "home" or "cloud"
 * chosen by voice, NULL reads the state into OUT; 0, or -1: no such service is set up */
struct tool_hooks { void (*due)(void); int (*speech)(const char *where, char *out, size_t cap); };
void tools_start(const struct tool_hooks *h);
/* What the Echo says by itself once it is free: one queue, any thread, core_lock not held.  A reminder comes by its time, and is in
 * state/ until it was said; so does a routine, which is not said but asked of the usual AI, whose answer is said; an alarm rings, and is said only when it was missed; an alert (said twice; rings when there is no voice) and a note are said first, and a restart forgets them */
enum item_kind { ITEM_TIMER, ITEM_REMINDER, ITEM_ROUTINE, ITEM_ALARM, ITEM_ALERT, ITEM_NOTE };      /* (the first four as numbers in state/) */
void tools_say(enum item_kind kind, const char *text);
int  tools_next(char *words, size_t cap, enum item_kind *kind);     /* what is to be said (a routine: asked) now: its number, 0 nothing.  It stays until tools_said */
void tools_said(int number, int aloud);             /* it was; not ALOUD: there is no voice, so it rings */
/* How an API wants a tool written: chat/completions, Claude's messages, OpenAI's Responses and Realtime, Gemini Live's functionDeclarations, MCP */
enum tool_style { TOOLS_CHAT, TOOLS_CLAUDE, TOOLS_OPENAI, TOOLS_GEMINI, TOOLS_MCP };
/* Who has them: an AI that answers a question, one in a live conversation, another program (direct_serve.c);
 * and an AI that looks at a conversation that is over for what is worth keeping, which has only what is for that.  A few are not for all */
enum tool_user { FOR_TURN = 1, FOR_LIVE = 2, FOR_PROGRAM = 4, FOR_LEARNING = 8 };
void tool_put(struct buf *b, enum tool_style s, const char *name, const char *about, const char *params);     /* ABOUT: a JSON string, PARAMS: JSON Schema */
void tools_list(struct buf *b, enum tool_style s, enum tool_user u);     /* U's, commas between: the inside of an array */
int  tools_have(const char *name, enum tool_user u);    /* NAME is among them */
const char *tools_aloud(const char *text);  /* somebody else has TEXT said here, once the Echo is free: NULL, or why not */
/* runs NAME with the arguments ARGS (token of an object in J, -1 none): what the AI is told of it.  PLACE: where the
 * Echo is, "" unknown.  L: the question's limit */
void tools_run(const char *name, const struct json *j, int args, const char *place, const struct limit *l, struct buf *out);
/* The same for another Echo, whose user wants it done here.  -1: not a tool for that */
int  tools_run_asked(const char *name, const struct json *j, int args, const struct limit *l, struct buf *out);
/* Adds what was asked of NAME and what it TOLD to what the AI did for an answer: items of a
 * JSON array, {name, args, told}, commas between.  An AI that sees its earlier answers without them takes them for guesses */
void tools_did(struct buf *did, const char *name, const struct json *j, int args, const char *told);
/* The settings page's (web.c /api/direct), no lock held.  In Home Assistant mode there are none */
void tools_items(struct buf *b);                    /* all that has a time, as a JSON array */
int  tools_plan(const char *args, char *err, size_t cap);       /* the settings page sets one: ARGS as an AI gives them to set_reminder, or with "alarm": true to set_alarm.  -1: why not */
int  tools_cancel(int number);                      /* 0: all of them.  How many went */
#define TOOLS_SNOOZE_MIN 9                          /* as clock radios have it since the 1950s */
int  tools_ring(int minutes, time_t *then);         /* all that rings here stops; MINUTES: the alarms ring again so much later, THEN.  How many there were */
void tools_now(struct buf *b);                      /* "It is Friday, 25 December 2026, 15:12 (EST)." */
#endif
