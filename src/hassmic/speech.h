/* How a text becomes sound at a service, and speech words.  A way (speech_<way>.c) stands for an interface, not for a model: what the model and
 * the voice are called is handed to it, and it knows none.  Which service has which way is said in speech.c, and nowhere else.
 * How to add one: docs/add-a-service.md */
#ifndef SPEECH_H
#define SPEECH_H
#include <stddef.h>
#include <stdint.h>
#include "direct_models.h"
#include "direct_wire.h"

#define SPEECH_RATE 24000                   /* 16 bit, mono: what every way gives */
#define SPEECH_PIECE (SPEECH_RATE / 5 * 2)  /* bytes handed on at once: 0.2 s, so that a cut is heard at once */

/* voice: "" leaves it to the service, or to the way where the service wants one named.  CONNECT_S to reach it, then SILENT_S at most without anything from it.  STOP: set by
 * another thread, it is given up within 250 ms */
struct speech_ask { const char *base, *key, *model, *voice; int connect_s, silent_s; const volatile int *stop; };

struct speech_way {
    const char *id;                         /* "" for the one that was the only one until 2026-12-26 (how a service did last is found by it) */
    /* Gets ready for a text that may come: at once, the rest in the background.  What it returns is for one say(), and for
     * drop() in any case, which does not wait either.  open NULL: this way has nothing to get ready but the connection, which the Echo then opens ahead; it may return NULL */
    void *(*open)(const struct speech_ask *a);
    void (*drop)(void *line);
    /* The only one that there must be.  TEXT to sound, piece by piece to DATA on the caller's thread, which may wait there, or end it with a value other than 0.
     * LINE: from open, or NULL.  0 all of it, else -1 and F */
    int (*say)(void *line, const struct speech_ask *a, const char *text, int (*data)(void *arg, const void *pcm, size_t n), void *arg, struct fault *f);
};

/* PCM (N samples, 16 bit, mono, at RATE) to words.  language: "" for any; language_as: what the service calls it, NULL: leave it
 * out.  name: NAMES names that may be said (direct_known.h), at most as many as names_as has room for.  0, and TEXT ("": nothing was said), else -1 and F */
struct speech_names {
    char as[32];                            /* what the service calls them: each goes in a field of this name, or all in one list */
    int most;                               /* so many at most; 0: it is told none */
    size_t bytes;                           /* not 0: they are one text there, commas between, no longer than this */
};
struct speech_names speech_names_at(const char *base);         /* how the service there is told them, as catalog.json has it */
struct hear_ask { const char *base, *key, *model, *language, *language_as; const char *const *name; int names; const struct speech_names *names_as; int connect_s, total_s; const volatile int *stop; const int16_t *pcm; size_t n; int rate; };
typedef int speech_hear(const struct hear_ask *a, char *text, size_t cap, struct fault *f);
void speech_wav(struct buf *b, const struct hear_ask *a);      /* its sound as a WAV file */
/* For the ways: the sound as a form's "file" to PATH, with the N fields of PART (name, value; an empty value is left out) and its names; AUTH as struct post has it.  The words are the "text" of the answer */
int  speech_form(const struct hear_ask *a, const char *path, const char *auth, const char *const part[][2], size_t n, char *text, size_t cap, struct fault *f);

struct speech_service {
    const char *id;                         /* its name in catalog.json, which has its address; NULL: any other server */
    speech_hear *hear;                      /* NULL: it only speaks */
    const char *language[2];                /* what its models for listening call the language, and what others there do */
    const struct speech_way *way;
    size_t most;                            /* bytes of a text it says at once: a longer one goes to it in pieces */
    const struct model_list *list;          /* where its models and voices are listed; NULL: as for the AIs there (ai.c) */
};
const struct speech_service *speech_at(const char *base);       /* never NULL */
#endif
