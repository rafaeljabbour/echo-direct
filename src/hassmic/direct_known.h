/* The names that this Echo knows and that somebody may say to it: of AIs, other Echos, lists, rooms, stations, a connected service's own.  For the service that
 * hears them (speech.h), which else takes a project called "shop" for "chat".
 *
 * Whoever has names gives them: a names_fn, and a place in the list in proto_direct.c.  Nobody else knows who they are */
#ifndef DIRECT_KNOWN_H
#define DIRECT_KNOWN_H
#include "direct_buf.h"

/* Its names of now, added to B, which ends with "[", as JSON strings with commas between: how many, or whether any.  Any thread that has the settings loaded (direct_conf.h), no lock held; it asks nobody and does not wait.
 * What a stranger's text named without the user does not belong there */
typedef int names_fn(struct buf *b);
void known_by(names_fn *const *who, int n);     /* once, before the first question */

/* A name that is longer, or has more words, is left out: a part of it would be another one.  The strictest that takes them is ElevenLabs, with 50 letters and 5 words
 * (elevenlabs.io/docs/api-reference/speech-to-text/convert, read 2026-12-27) */
#define KNOWN_MAX 100
#define KNOWN_LONG 50                       /* bytes */
#define KNOWN_WORDS 5
struct known { int n; const char *name[KNOWN_MAX]; char text[KNOWN_MAX][KNOWN_LONG + 1]; };
/* All of them, each once, whatever its capitals, on one line and without <>{}[]\ (which OpenAI or ElevenLabs refuse).  They take turns, so that nobody's many keep out another's few */
void known_now(struct known *k);
#endif
