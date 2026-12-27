/* What other programs may have done by this Echo in direct mode: see direct_serve.c */
#ifndef DIRECT_SERVE_H
#define DIRECT_SERVE_H
#include "direct_buf.h"

/* A POST to /mcp.  The headers, "" for none; origin: a web page sent it.  gone(arg): 1 once whoever sent it has hung up, for a request that
 * waits (NULL: nobody can tell, and none does) */
struct served { const char *token, *version, *method, *name, *body; int origin; int (*gone)(void *arg); void *arg; };
int  serve_answer(const struct served *q, struct buf *out);     /* the HTTP status; OUT: JSON, or nothing */
#define SERVE_TOKEN 48
int  serve_switch(int on, char token[SERVE_TOKEN]);     /* on: with a new TOKEN, which nobody can read again, and the one before is worth nothing.  0, or -1: not written */
int  serve_on(void);
int  serve_code(char code[SERVE_TOKEN]);    /* a program connects itself with CODE (direct_serve.c "connect"): once, soon, and it switches this on.  0, or -1 */
void serve_programs(struct buf *b, int there);      /* the names of those that did, as a JSON array, the newest last; THERE: of those that are there now */
int  serve_joined(void);                    /* how often one did since the start, the same one again too */
int  serve_forget(const char *name);        /* that one's token is worth nothing and its connection is gone.  0, or -1: there is none */
#endif
