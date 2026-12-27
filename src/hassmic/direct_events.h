/* Server-sent events as they come in (html.spec.whatwg.org, "Server-sent events"): an AI's words, a voice's sound and a tool server's answers are written so.
 * Lines end with CR, LF or both, a read may end anywhere, several "data" lines are one text with line ends between them, an empty line ends the event */
#ifndef DIRECT_EVENTS_H
#define DIRECT_EVENTS_H
#include "direct_buf.h"
struct events {
    size_t most;                            /* bytes of one event: a longer one is the end */
    int (*event)(void *arg, struct buf *data); void *arg;       /* the data of one, never empty; it may keep the buffer and leave a zeroed one.  Not 0: no more of them */
    char id[200]; long retry_ms;            /* the last event's, "" where it has none that a header can carry; the wait it asks for, 0 none */
    struct buf line, data; char next[200]; int cr;      /* what came of an event that is not over; its id; the last byte was a CR */
};
int  events_take(struct events *e, const void *d, size_t n);    /* 0; 1: `event` wants no more; -1: more than MOST, or no memory */
int  events_end(struct events *e);          /* the answer came whole: an event counts though its last line, or the empty one after it, has no end.  As events_take */
void events_again(struct events *e);        /* another answer goes on after the event ID: what was not over is forgotten */
void events_free(struct events *e);
#endif
