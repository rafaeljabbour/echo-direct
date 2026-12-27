/* A connection to a program that the Echo cannot reach, but that reaches the Echo: see direct_held.c */
#ifndef DIRECT_HELD_H
#define DIRECT_HELD_H
#include "direct_buf.h"

#define HELD_URL "held:"                    /* such a connection's address: "held:" and the program's name */

/* The program's side (direct_serve.c).  A program has one wait at a time: a newer one ends the one before */
int  held_sit(const char *name, int renews, unsigned *turn);        /* NAME begins to wait, as its TURN, and says whether it RENEWS itself.  1: it was away until now */
/* until something is asked of it, or its time is over, or GONE(ARG) says that nobody waits any more (NULL: nobody can tell, so it is not
 * waited at all): the requests into OUT, one after the other with commas between */
void held_wait(const char *name, unsigned turn, int (*gone)(void *arg), void *arg, struct buf *out);
void held_answer(const char *name, long long id, const char *body);     /* its answer to the request ID, if that still waits for one */
/* What the Echo said aloud here in the words of the program NAME (its use of the tool "say"): so it is known whom an answer from the room is for */
void held_said(const char *name, const char *text);
/* When it last said WHAT for NAME, a name or a number, as whole words; "": any words, or with NUMBER any that have a number in them.  0: never, or not among the last SAID of
 * them.  SETTLED 0: only what nobody has answered yet; 1: that too, once there was an answer; -1: and the words that are found are answered now */
long long held_heard(const char *name, const char *what, int number, int settled);
int  held_there(const char *name);          /* it waits now, or did a moment ago: 2, and it renews itself */
void held_end(const char *name);            /* it is no program of ours any more */

/* The Echo's side (direct_mcp.c): BODY to the program NAME, and its answer to the request ID into OUT (ID 0: a note, which gets none), by END
 * (limit_now's clock) or until STOP.  0, or -1 and WHY.  SENT: the program took it, whatever came of it */
int  held_ask(const char *name, const char *body, int id, long long end, const volatile int *stop, struct buf *out, int *sent, char *why, size_t cap);
#endif
