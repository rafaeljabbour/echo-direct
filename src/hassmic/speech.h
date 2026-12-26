/* How a text becomes sound at a service.  A way (speech_<way>.c) stands for an interface, not for a model: what the model and
 * the voice are called is handed to it, and it knows none.  Which service has which way is said in speech.c, and nowhere else */
#ifndef SPEECH_H
#define SPEECH_H
#include <stddef.h>
#include "direct_wire.h"

#define SPEECH_RATE 24000                   /* 16 bit, mono: what every way gives */

/* voice: "" leaves it to the service.  CONNECT_S to reach it, then SILENT_S at most without anything from it.  STOP: set by
 * another thread, it is given up within 250 ms */
struct speech_ask { const char *base, *key, *model, *voice; int connect_s, silent_s; const volatile int *stop; };

struct speech_way {
    const char *id;                         /* "" for the one that was the only one until 2026-12-26 (how a service did last is found by it) */
    /* Gets ready for a text that may come: at once, the rest in the background.  What it returns is for one say(), and for
     * drop() in any case, which does not wait either.  open NULL: this way has nothing to get ready; it may return NULL */
    void *(*open)(const struct speech_ask *a);
    void (*drop)(void *line);
    /* TEXT to sound, piece by piece to DATA on the caller's thread, which may wait there, or end it with a value other than 0.
     * LINE: from open, or NULL.  0 all of it, else -1 and F */
    int (*say)(void *line, const struct speech_ask *a, const char *text, int (*data)(void *arg, const void *pcm, size_t n), void *arg, struct fault *f);
};

struct speech_service {
    const char *id, *base;                  /* its name in catalog.json; its address, NULL: any other server */
    const char *auth;
    const char *language;                   /* what /audio/transcriptions calls the language there */
    const struct speech_way *way;
};
const struct speech_service *speech_at(const char *base);       /* never NULL */
#define OPENAI "https://api.openai.com/v1"
const char *openai_url(void);              /* that, or the tests' stand-in of it */
void speech_services(struct buf *b);        /* for the settings page: [{goes_to, listen, speak}], the last one's goes_to "": any other */
#endif
