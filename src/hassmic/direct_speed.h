/* How fast this Echo speaks (direct_speed.c): one number for all that is spoken here, the AI's voice, podcasts and audiobooks, never music or radio.
 * It is in state/speed, so it is there after a restart, and each Echo has its own.  Who has sound asks speed_now() and gives both to direct_stretch.h.
 * Any thread, no lock */
#ifndef DIRECT_SPEED_H
#define DIRECT_SPEED_H
#include "direct_buf.h"
#include "json.h"

int  speed_now(void);                       /* percent, 100 as it was spoken */
int  speed_set(int percent);                /* 0; -1 there is no such speed, or it could not be saved */
void speed_put(struct buf *b);              /* for the page: ,"speed":100,"speeds":[...], the steps from slow to fast */
void speed_tool(const struct json *j, int a, struct buf *b);
void speed_voice(struct buf *pcm, int rate);       /* a whole voice, 16 bit mono, as it is to be heard now; as it was where there is no memory */
#endif
