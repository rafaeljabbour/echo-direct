/* What the Echo notices by itself, for direct mode: light, motion, sounds, temperature, Wi-Fi: see direct_sense.c */
#ifndef DIRECT_SENSE_H
#define DIRECT_SENSE_H
#include <stddef.h>
#include "direct_buf.h"
#include "json.h"

/* direct mode starts: the sensors whose setting is on run from here (Home Assistant mode: proto_esphome.c serve).  SAY
 * speaks a text once the Echo is free (proto_direct.c say_later: it takes core_lock) */
void sense_start(void (*say)(const char *id, const char *text));
void sense_heard(const char *event);                /* struct proto's sound: core_lock held, the detector's thread */
#define SENSE_ALERT "alert-"                        /* how the id of what it has said begins: no reminder */

/* The AIs' tools (direct_tools.c); no lock held */
void sense_room(struct buf *b);
void sense_notify(const struct json *j, int args, struct buf *b);

/* The settings page's (web.c /api/sense), in either mode; no lock held */
void sense_status(struct buf *b);                   /* the phone alert's address never: whether there is one, and its server */
int  sense_save(const char *json, char *err, size_t cap);      /* {"phone": address, "" for none}.  0, or -1 and why */
int  sense_try(void);                               /* a test message in the background: sense_status has the outcome.  -1: one is under way, or no address */
#endif
