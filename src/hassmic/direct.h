/* Direct mode (proto_direct.c, docs/direct.md) for main.c and the settings page (web.c /api/direct) */
#ifndef DIRECT_H
#define DIRECT_H
#include <stddef.h>
void direct_start(void);                    /* this start is in direct mode: its worker */
int  direct_running(void);

/* The settings page's.  They take their own locks and may be called in either mode; none holds core_lock */
char *direct_status(void);                  /* everything but the keys, as JSON: to be freed; NULL: no memory */
int  direct_save(const char *json, char *err, size_t cap);     /* 0, or -1 and why */
int  direct_try(const char *what);          /* "listen", "speak" (or either with "-backup") or a route's number, tried in the background: direct_status
                                               has the outcome.  -1: another is still running */
int  direct_speech(const char *where);      /* "home", "cloud" or "saved": which speech service comes first.  0, or -1 */
int  direct_connect(int direct);            /* direct mode or Home Assistant from the next start, and that start now.  -1 not
                                               written, -2 no AI set up yet */
#endif
