/* Direct mode (proto_direct.c, docs/direct.md) for main.c and the settings page (web.c /api/direct) */
#ifndef DIRECT_H
#define DIRECT_H
#include <stddef.h>
void direct_start(void);                    /* this start is in direct mode: its worker */
int  direct_running(void);
void direct_place(char *out, size_t cap);   /* the town that was saved, "" for none */
void direct_local_name(char *out, size_t cap);      /* the name by which the Echo is found in its network, "kitchen.local" */

/* The settings page's.  They take their own locks and may be called in either mode; none holds core_lock */
struct buf; struct kind;
/* A path of the page's (direct_page.c has them all): what a GET shows, and a POST too once it is done; and what a POST may ask.  Both are for a
 * signed-in browser alone: web.c looks before any of it runs.  Or ECHO, and nothing else: another Echo asks, with no login; it proves that
 * itself.  Not 0: refused */
struct direct_row { const char *path; void (*show)(struct buf *to); const struct kind *kinds; int (*echo)(const char *body, struct buf *answer); };
const struct direct_row *direct_row(const char *path);      /* NULL: none of ours */
void direct_status(struct buf *to);         /* what /api/direct shows: everything but the keys, as JSON.  TO: empty before */
/* One request at W, by its words, NULL: a GET.  What is sealed in ASK begins at direct_sealed(), 0: nothing is; OPENED is that in clear, NULL: it
 * could not be opened.  D is all 0 before, and has one of the three after */
struct direct_done {
    int code; char err[300];                /* not done: the HTTP status, and why */
    char *json;                             /* or the answer, to be freed */
    const char *name; char secret[160];     /* or this secret by its NAME, for the browser that asked alone */
};
size_t direct_sealed(const struct direct_row *w, const char *ask);
void direct_do(const struct direct_row *w, const char *ask, const char *opened, struct direct_done *d);
int  direct_save(const char *json, char *err, size_t cap);     /* 0, and what changed is tried as direct_try() does; or -1 and why; -2 (and why): its "rev" is not that of what is saved now */
int  direct_connection(const char *title, const char *url, int add, char *err, size_t cap);      /* a program's own (direct_save.c): 0, or -1 and why */
int  direct_take(const char *json, char *err, size_t cap);     /* as direct_save, but it is another Echo's direct.json with its keys, whatever is saved here */
char *direct_give(void);                    /* ours to all other Echos: peers_give(), to be freed; NULL: no memory */
int  direct_try(const char *what);          /* "listen", "speak" (or either with "-backup"), a route's number, "live-" and that or "connection-" and its number, tried in the background: direct_status
                                               has the outcome.  -1: there is no such entry */
int  direct_speech(const char *where);      /* "home", "cloud" or "saved": which speech service comes first.  0, or -1 */
int  direct_connect(int direct);            /* direct mode or Home Assistant from the next start, and that start now.  -1 not
                                               written, -2 no AI set up yet */
void direct_unlearn(void);                  /* what people said and no AI looked through yet is let go, also where one is at it: everything is to be forgotten, or nothing learned.  Before what is known goes */
const char *direct_noticed(const char *text, int replaces, int *number);      /* notes_notice for the AI that looks through it now, unless that was let go meanwhile */
void direct_turn(const char *q, const char *did, const char *a, int home);      /* what was said at another Echo that this one heard being asked too (direct_peers.c); HOME: to an AI at home */
#endif
