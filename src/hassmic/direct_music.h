/* Music by name, through Music Assistant, for the AIs of direct mode.  See direct_music.c */
#ifndef DIRECT_MUSIC_H
#define DIRECT_MUSIC_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"

int  music_rooms(struct buf *b);            /* the names of Music Assistant's speakers as JSON strings, commas between: how many.  0 while it is not connected */
void music_now(int sounds, struct buf *b);  /* what plays at this Echo, wherever it comes from (SOUNDS: something does), and when the sleep timer stops it, as JSON */
/* the AIs' tool "play_music" (direct_tools.c): the arguments A of J, what came of it into B as JSON.  L: the question's limit */
void music_tool(const struct json *j, int a, const struct limit *l, struct buf *b);
#endif
