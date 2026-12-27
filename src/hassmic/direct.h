/* Direct mode (proto_direct.c, docs/direct.md) for main.c and the settings page (web.c /api/direct) */
#ifndef DIRECT_H
#define DIRECT_H
#include <stddef.h>
void direct_start(void);                    /* this start is in direct mode: its worker */
int  direct_running(void);
void direct_place(char *out, size_t cap);   /* the town that was saved, "" for none */
void direct_local_name(char *out, size_t cap);      /* the name by which the Echo is found in its network, "kitchen.local" */

/* The settings page's.  They take their own locks and may be called in either mode; none holds core_lock */
char *direct_status(void);                  /* everything but the keys, as JSON: to be freed; NULL: no memory */
char *direct_models(void);                  /* what the services list, by their address: {<address>: models_put()}, likewise */
char *direct_timers(void);                  /* what is set at the other Echos (peers_timers), likewise; it asks them, for 4 s at most.  "known" of direct_status: how many there are */
/* One request of the page, by its words (direct_page.c has them all).  What is sealed in ASK begins at direct_sealed(), 0: nothing is; OPENED is
 * that in clear, NULL: it could not be opened.  D is all 0 before, and still when it is done and the answer is direct_status() */
struct direct_done {
    int code; char err[300];                /* not done: the HTTP status, and why */
    char *json;                             /* or the answer is this one, to be freed */
    const char *name; char secret[160];     /* or this secret by its NAME, for the browser that asked alone */
};
size_t direct_sealed(const char *ask);
void direct_do(const char *ask, const char *opened, struct direct_done *d);
int  direct_save(const char *json, char *err, size_t cap);     /* 0, and what changed is tried as direct_try() does; or -1 and why; -2 (and why): its "rev" is not that of what is saved now */
int  direct_connection(const char *title, const char *url, int add, char *err, size_t cap);      /* a program's own (direct_save.c): 0, or -1 and why */
int  direct_take(const char *json, char *err, size_t cap);     /* as direct_save, but it is another Echo's direct.json with its keys, whatever is saved here */
char *direct_give(void);                    /* ours to all other Echos: peers_give(), to be freed; NULL: no memory */
int  direct_try(const char *what);          /* "listen", "speak" (or either with "-backup"), a route's number, "live-" and that or "connection-" and its number, tried in the background: direct_status
                                               has the outcome.  -1: there is no such entry */
int  direct_speech(const char *where);      /* "home", "cloud" or "saved": which speech service comes first.  0, or -1 */
int  direct_wake(const char *id);           /* the wake word to listen for, by its id in direct_status.  0, -1: none of that id, -2: it is the live conversations' */
int  direct_connect(int direct);            /* direct mode or Home Assistant from the next start, and that start now.  -1 not
                                               written, -2 no AI set up yet */
void direct_unlearn(void);                  /* what people said and no AI looked through yet is let go, also where one is at it: everything is to be forgotten, or nothing learned.  Before what is known goes */
const char *direct_noticed(const char *text, int replaces, int *number);      /* notes_notice for the AI that looks through it now, unless that was let go meanwhile */
void direct_turn(const char *q, const char *did, const char *a, int home);      /* what was said at another Echo that this one heard being asked too (direct_peers.c); HOME: to an AI at home */
#endif
