/* What direct mode's conversations and voices share on the way to a service (direct_wire.c): a request, a WebSocket, and
 * why there is no answer, brought to one form whoever it came from.  And two things each API wants its own way: whether an
 * address is at home, and how a tool is written */
#ifndef DIRECT_WIRE_H
#define DIRECT_WIRE_H
#include "direct_buf.h"
#include "json.h"
#include "ws.h"

/* status: FAULT_CUT given up from here, FAULT_BUSY a call or another conversation is on (said: the sentence to be said aloud), 0
 * not reached, FAULT_ODD an answer nobody understands, else an HTTP status (a WebSocket's reason brought to the nearest).  said: the provider's own words, or the
 * body it refused with, whole enough to be read as JSON.  lent: the connected services' tools had been offered to it */
enum { FAULT_CUT = -1, FAULT_BUSY = -2, FAULT_ODD = -3 };
struct fault { int status, lent; char code[64], said[4096]; };
int  fault_is(struct fault *f, int status, const char *said);      /* -1 */

/* POST BODY to BASE + PATH (NULL: a GET).  HEADERS: "Name: value" lines, NULL at the end; AUTH: the one with the key, %s its place, left
 * out where KEY is "".  Times as http.h has them.  0: a 2xx, its body in OUT, or given to DATA; else -1, F, and in OUT what
 * the server said, the key struck out */
struct post {
    const char *base, *path, *auth, *key, *const *headers; int connect_s, total_s, low_s; const volatile int *stop;
    int (*data)(void *arg, const void *d, size_t n); void *arg;
};
int  wire_post(const struct post *p, const struct buf *body, struct buf *out, struct fault *f);
extern __thread long wire_up_ms;            /* of this thread's last wire_post: how long BODY took until the service had all of it, 0: it never had */
int  wire_there(const char *url, const volatile int *stop, struct fault *f);     /* 1: something answers at that address, whatever it says; else F says why not */

/* Connections to services over TLS stay open for the next request.  READY: one to BASE's, when there is none, so that a question need not wait for it;
 * nothing is sent.  REST: all are closed; whoever asks calls it once nobody talks */
void wire_ready(const char *base, const volatile int *stop);
void wire_rest(void);

/* A WebSocket to the service at the http or https address BASE.  ADDRESS writes the path, from BASE's own and MODEL.  0, or -1 and F */
struct dial { const char *base, *auth, *key, *model; void (*address)(struct buf *path, const char *base, const char *model); const volatile int *stop; };
int  wire_dial(struct ws *w, const struct dial *d, struct fault *f);
void wire_closed(const struct ws *w, struct fault *f);  /* the service ended it by itself: as a fault */
int  direct_home_url(const char *url);      /* its host is in the home network, by its address or name (no lookup) */
/* How an API wants a tool written: chat/completions, Claude's messages, OpenAI's Responses and Realtime, Gemini Live's functionDeclarations, MCP */
enum tool_style { TOOLS_CHAT, TOOLS_CLAUDE, TOOLS_OPENAI, TOOLS_GEMINI, TOOLS_MCP };
void tool_put(struct buf *b, enum tool_style s, const char *name, const char *about, const char *params);     /* ABOUT: a JSON string, PARAMS: JSON Schema */
char *wire_string(const struct json *j, int t);         /* a string of J of any length, to be freed; NULL: none */
char *wire_lines(const struct json *j, int t);          /* the same with its line ends, which are spaces there */
void wire_raw(struct buf *b, const struct json *j, int t);      /* a value of J as it was written, "null" for none */
char *wire_text(const struct json *j, int t);           /* the same as a string to be freed */

#define GEMINI_AUTH "x-goog-api-key: %s"
#define GEMINI_CUT "/openai"                /* its own API is at the address of its OpenAI-style one without this */
void base_without(const char *at, const char *cut, char out[256]);      /* the address AT without CUT, where it ends so */

/* OpenAI's Realtime API, for a conversation as for a voice */
#define OPENAI_AUTH "Authorization: Bearer %s"
void openai_address(struct buf *path, const char *base, const char *model);
void openai_fault(const struct json *j, int err, struct fault *f);     /* ERR: {type, code, message} */
#endif
