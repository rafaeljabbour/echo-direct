/* The user's phone in direct mode: texts to it, and a ring to find it by.  See direct_phone.c */
#ifndef DIRECT_PHONE_H
#define DIRECT_PHONE_H
#include <stddef.h>
#include "direct_call.h"

/* title, link (what a tap opens), priority (ntfy's words): NULL or "" the usual */
struct phone_text { const char *text, *title, *link, *priority; };
int  phone_set(void);                       /* 1: there is one */
/* 0: the phone's server took it.  -1: WHY it did not, or that nobody knows whether it did.  Blocks, no lock held; L: may be NULL */
int  phone_send(const struct phone_text *t, const struct limit *l, char *why, size_t cap);

/* By itself, to its best: tried again twice, over half a minute.  Blocks, no lock held */
void phone_tell(const char *text, const char *title, const char *priority);
void phone_rang_out(const char *names);     /* nobody stopped a ring: told, if the user wants that.  Any lock */
void phone_not_done(const char *reminder);  /* the same for a reminder that was said again and again, and nobody said that it is done */
int  phone_rings(int want);                 /* the switch for it, 0 or 1.  -1: not saved */

/* The AIs' tools (direct_tools.c): one while there is a phone, the other while there is none */
int  phone_unset(void);
tool_fn phone_tool, phone_setup_tool;

/* The settings page's (direct_page.c /api/phone) */
void phone_status(struct buf *b);           /* whether there is one, its server, how the last text did; never the address */
int  phone_save(const char *json, char *err, size_t cap);      /* {"phone": address, "" for none}.  0, or -1 and why */
/* For the other Echos (direct_peers.c): the address as a JSON string, "" for none, and one that came so (none: what is there stays) */
void phone_give(struct buf *b);
void phone_take(const struct json *j, int t);
int  phone_try(int ring);                   /* a test text or a ring in the background: phone_status has the outcome.  -1: one is under way, or no phone */
#endif
