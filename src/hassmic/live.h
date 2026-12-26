/* A live conversation of direct mode: the room's sound goes to an AI all the time and its voice comes back, and either
 * side may talk over the other (docs/live.md).  live.c knows no provider's messages, live_<provider>.c nothing of threads,
 * sound and settings.  One conversation at a time. */
#ifndef LIVE_H
#define LIVE_H
#include <stddef.h>
#include <stdint.h>
#include "direct_buf.h"
#include "direct_tools.h"
#include "json.h"

/* ---------------------------------------------------------------- for proto_direct.c, main.c and the tools */

/* Why there is no conversation, or no longer one.  status: LIVE_CUT given up from here, LIVE_BUSY a call or another
 * conversation is on (said: which, to be said aloud), 0 not reached, else an HTTP status (a WebSocket's reason brought to
 * the nearest).  said: the provider's own words, or the body it refused with, whole enough to be read as JSON.  lent: the
 * connected services' tools had been offered to it */
enum { LIVE_CUT = -1, LIVE_BUSY = -2 };
struct live_fault { int status, lent; char code[64], said[4096]; };
#define LIVE_TURNS 6                    /* of a conversation, the last ones, are kept to its end */

/* url: where the AI's requests go, whose host alone gets the key.  model, voice: "" the usual one.  name: as said and
 * shown.  about: the instructions.  lent: with the connected services' tools (mcp_list).  first: what the user said to
 * begin with, NULL nothing; or pcm, N samples at 16 kHz of it.  over: the conversation ended, by a fault or (NULL)
 * otherwise.  kept: a question, what was done for it (tools_did, NULL nothing) and its answer (what was heard of it), each
 * "" where there was none, for each of the last turns, as soon as it ends.
 * Both on a thread of live.c's without a lock.  All is copied */
struct live_ask {
    const char *service, *url, *key, *model, *voice, *name, *about, *place, *first;
    int lent; const int16_t *pcm; size_t n;
    void (*over)(const char *name, const struct live_fault *f);
    void (*kept)(const char *q, const char *did, const char *a);
};
/* Connects, and has the conversation run when it returns 0; -1 with the reason in F.  Any thread, no lock held.  *STOP
 * is looked at once; from then on live_cancel gives up */
int  live_talk(const struct live_ask *a, const volatile int *stop, struct live_fault *f);
int  live_try(const struct live_ask *a, struct live_fault *f);      /* connects, and that is all */

/* Any lock or none: a mark is left, the conversation's own thread does the rest.  1: there was one.  WHY for the log, not
 * copied */
int  live_stop(const char *why);
void live_cancel(void);                 /* one that is still connecting */
int  live_on(void);
void live_goodbye(struct buf *out);     /* the tool end_conversation: what is being said is said to its end */

const char *live_named(const char *service);    /* what people call SERVICE, a word or more with commas between; NULL: there is no such service */
void live_services(struct buf *b);              /* for the settings page: [{id, model, models, voices}] */

/* ---------------------------------------------------------------- a provider: live_<provider>.c */

struct live_told { const char *id, *name, *result; };           /* a tool's answer, RESULT is JSON */

struct live_service {
    const char *id, *called;            /* in the settings; as people say it */
    const char *model, *voice;          /* the usual ones; voice "" leaves it to the service */
    const char *voices, *models;        /* for the page: the voices there are, commas between them; where its models are listed */
    int rate_in, rate_out;              /* the microphone's and the voice's samples a second, 16 bit mono: divisors of 48000 */
    const char *auth;                   /* the header with the key, %s its place */
    enum tool_style tools;
    void (*address)(struct buf *path, const char *base, const char *model);     /* BASE: the path of the AI's own address, "/v1" */
    void (*hello)(const char *model, const char *voice, const char *about, const char *tools);      /* sends the first message; TOOLS: the inside of the list */
    void (*audio)(struct buf *b, const char *b64);      /* the message with this piece of the microphone */
    void (*text)(const char *words);                    /* sends what the user is taken to have said, to be answered */
    void (*event)(const struct json *j);                /* a message came; calls what is below */
    void (*told)(const struct live_told *t, int n);     /* sends the tools' answers, all of one live_tools_go; on another thread than event */
};
extern const struct live_service live_gemini, live_openai;

/* What a provider's file calls, holding no lock that live.c could wait for; from event() unless it says otherwise */
int  live_send(struct buf *b);                          /* a message, freed here; from anywhere.  -1: not sent */
void live_ready(void);                                  /* hello was taken */
void live_voice(const char *b64, size_t n, const char *item);   /* a piece of the AI's voice; ITEM: which utterance, "" the service has no names for them.  Never waits */
int  live_cut(char *item, size_t cap);                  /* the user talks over it: silence now.  How many ms of ITEM were heard, -1: nothing was left to say */
void live_talker(int on, const char *item);             /* the user speaks, or no longer; ITEM: which utterance of theirs */
void live_heard(const char *words, const char *item);   /* what the user said, whole or bit by bit */
void live_said(const char *words, int whole);           /* what the AI says, bit by bit; WHOLE: that was all until its next sound.  After live_cut for what that cut */
char *live_string(const struct json *j, int t);         /* a string of J of any length, to be freed; NULL: none */
void live_tool(const char *id, const char *name, const char *args);     /* it wants a tool; ARGS: JSON, copied */
void live_tools_go(void);                               /* these were all for now: run them, then told() */
void live_untool(const char *id);                       /* it no longer wants the answer of that one */
void live_leaving(int seconds);                         /* the service closes the connection in so long */
void live_failed(int status, const char *code, const char *said);       /* no conversation (any more); as live_fault */
#endif
