/* What other programs may have done by this Echo in direct mode: see direct_serve.c */
#ifndef DIRECT_SERVE_H
#define DIRECT_SERVE_H
#include "direct_buf.h"

/* A POST to /mcp.  The headers, "" for none: token, of "Authorization: Bearer"; proof, of "Authorization: Echo", with which a program that
 * connected itself shows that it knows its key (direct_serve.c).  origin: a web page sent it.  gone(arg): 1 once whoever sent it has hung
 * up, for a request that waits (NULL: nobody can tell, and none does).  key, nonce, sign: serve_answer's; begin with zeros */
struct served { const char *token, *proof, *version, *method, *name, *body; int origin; int (*gone)(void *arg); void *arg; unsigned char key[32]; char nonce[33], sign[33]; };
/* the HTTP status; OUT: JSON, or nothing.  q->sign: "", or what the header "Echo-Proof" has to say of this answer, which then is sent as
 * it stands in OUT, empty too */
int  serve_answer(struct served *q, struct buf *out);
#define SERVE_TOKEN 48
int  serve_switch(int on, char token[SERVE_TOKEN]);     /* on: with a new TOKEN, which nobody can read again, and the one before is worth nothing.  0, or -1: not written */
int  serve_on(void);
int  serve_code(char code[SERVE_TOKEN]);    /* a program connects itself with CODE (direct_serve.c "connect"): once, soon, and it switches this on.  0, or -1 */
enum { SERVE_ALL, SERVE_THERE, SERVE_OLD };
void serve_programs(struct buf *b, int which);      /* the names of those that did, as a JSON array, the newest last; or of those that are there now; or of these the ones that do not renew themselves */
int  serve_joined(void);                    /* how often one did since the start, the same one again too */
int  serve_forget(const char *name);        /* that one's token is worth nothing and its connection is gone.  0, or -1: there is none */
#endif
