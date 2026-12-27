/* Music Assistant's own API (its websocket, port 8095), for the screen's music pages (src/ui/music.c): the library,
 * search, the queue, the players and their groups.  Sendspin (sendspin.c) plays and says what plays; this browses and
 * groups.  See mass.c. */
#ifndef MASS_H
#define MASS_H
#include <stddef.h>
#include "direct_limit.h"

void   mass_start(void);
void   mass_peer(const char *ip);              /* sendspin.c: the address a Music Assistant server played here from */
void   mass_self_changed(void);                /* sendspin.c: its client id or its multichannel group changed */
/* the settings page: the server's URL and a long-lived token ("" keeps the one there is, for the same URL only; "-"
 * forgets it).  A token only ever goes to the address it was saved with: with a token, a URL is needed (the page gives
 * the one it showed as found).  0 saved, -2 a token and no URL, -3 a kept token and another URL, -4 https, -1 not
 * written */
int    mass_set(const char *url, const char *token);
size_t mass_status_json(char *o, size_t cap);  /* {"state","text","url","found","token"}: the page's row */
void   mass_ui(const char *line);              /* a request of the screen's UI (scene.h: ml, mplay, mq, mg, mv, mgv, mhere, img) */
void   mass_replay(void);                      /* the UI started anew: what it was told, again */
/* The same API for somebody who waits for the answer (direct_music.c: the AIs' tool).  No lock held for any of these */
int    mass_up(void);                          /* logged in */
int    mass_on(void);                          /* mass_start came: the settings page has its row */
struct mass_room { char id[96], name[64], playing[160], leader[96]; int here, avail, state; };     /* state: 1 it plays, 2 paused; leader:
                                                  whom it plays along with ("" nobody), a group's player or another room */
int    mass_rooms(struct mass_room *r, int max);        /* the speakers Music Assistant shows, this Echo among them once it knows it */
/* COMMAND with ARGS (a JSON object): its result as JSON text into *RESULT (NULL: none wanted; to be freed, NULL without one) and 0,
 * or -1 and why */
int    mass_ask(const char *command, const char *args, int ms, const struct limit *l, char **result, char *why, size_t cap);
void   mass_stop(void);                        /* the UI given up: no session until hassmic starts again */
#endif
