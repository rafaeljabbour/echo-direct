/* What the Echo notices by itself, for direct mode: light, motion, sounds, temperature, Wi-Fi: see direct_sense.c */
#ifndef DIRECT_SENSE_H
#define DIRECT_SENSE_H
#include <stddef.h>
#include "direct_call.h"

/* direct mode starts: the sensors whose setting is on run from here (Home Assistant mode: proto_esphome.c serve) */
void sense_start(void);
void sense_heard(const char *event);                /* struct proto's sound: core_lock held, the detector's thread */

/* The AIs' tools (direct_tools.c); no lock held */
tool_fn sense_room, sense_notify;

/* The settings page's (direct_page.c /api/sense), in either mode; no lock held */
void sense_status(struct buf *b);
#endif
