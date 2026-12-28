/* What the settings of direct mode say (direct_conf.c): state/direct.json as it was read, and what it asks of which service.
 * `conf` is each thread's own copy: conf_load() reads the file anew, and what that thread asks afterwards is by that copy, whatever is saved meanwhile.  So
 * there is no lock, and an entry's number (its token in `conf`) is good only until the same thread loads again.  Nothing here asks a service */
#ifndef DIRECT_CONF_H
#define DIRECT_CONF_H
#include <stddef.h>
#include "ai.h"
#include "direct_buf.h"
#include "direct_state.h"
#include "json.h"
#include "speech.h"

/* All that the settings ask a service for: AS "ai", "live", "listen" or "speak", O the entry that says where and how.  Listening
 * and speaking are always among them: without an entry (O -1) they go to OpenAI */
#define ROUTES_MAX 12
#define KEY_MAX 400
#define USES (2 * ROUTES_MAX + 4)
struct use { const char *as; int o; };
enum { HEAR, SAY, THINK, LIVE };
extern const char *const part_names[];           /* each of the four as the settings call it ("ai" for thinking): a use's `as` */
int  part_of(const char *as);
int  conf_uses(const struct json *j, struct use *u);     /* J's, into U[USES]: how many */

extern __thread struct json conf; extern __thread char *conf_text;      /* the settings as this thread read them last, and their text; conf.t NULL: none */
/* What an entry for an AI, listening or speaking has in plain words: a new one is named here, and saved, shown on the page and part of what is tried (use_id_of) by that.
 * The first FIELDS_KNOWN have rules of their own in the save and in use_id_of */
#define FIELDS_KNOWN 3
extern const char *const conf_fields[];         /* NULL at its end */
void direct_runs(void);                     /* this start is in direct mode: direct_running() (direct.h) says so from now on */
int  conf_load(void);                       /* reads them anew: 0, or -1 and none (said in the log) */
void conf_free(void);
int  conf_need(void);                       /* for a thread that may have none: 1 when it loaded them now, and is to conf_free() them */
const char *conf_str(int obj, const char *key, const char *def, char *out, size_t cap);     /* OBJ's KEY, or DEF where it has none */
int  conf_entry(const char *what);               /* the entry that the page calls WHAT ("listen", "speak-backup", a route's number, "live-" or "connection-" and a number), -1 none */

/* An entry's service.  O: its token; J: the settings, where they are not this thread's (what a save sends) */
const char *service_url(const struct json *j, int obj, char *out, size_t cap);      /* where its requests go, without the slash at its end */
const char *service_key(int o, char *out, size_t cap);         /* its key, "" none */
int  key_at(const struct json *j, const char *url, char *out, size_t cap);         /* the key of the service at URL.  1, or 0 and "" */
int  own_key(const struct json *j, const char *label, const char *url, char *out, size_t cap);      /* the key called LABEL that one entry has for itself.  Likewise */
const char *own_label(int o, char *out, size_t cap);            /* of O's own key, "" where it uses the service's */
int  at_home(int o);                        /* its address is in the home network */
int  is_proven(int o);                      /* it shows a certificate, so it is the one that was set up; over plain http anybody in the network may answer for it */
const struct ai_service *ai_of(int o);
const struct speech_service *speech_of(int o);
const struct model_list *model_list_of(int o);    /* where its models are listed */
const char *id_in_catalog(int part, int o, char out[20]);       /* its id in catalog.json, "other": none that does PART there */
int  entry_of(int part, int o);             /* where O says what it is asked for as PART: a live conversation has a place of its own in its AI's entry */
const char *usual_of(int part, int o, const char *what, char *out, size_t cap);      /* the catalog's suggestion for it: WHAT is "model" or "voice" */
int  its_own(int part, int o);              /* that suggestion is for this very service, not for any that is made alike */

/* Which AI.  A route is an AI's entry, by its token */
const char *word_start(const char *s);            /* S from its first letter or digit on */
const char *after_name(const char *text, const char *name);         /* TEXT after the words of NAME it begins with (case and punctuation aside), or NULL */
int  route_of(const char *text, int usual, const char **rest);  /* the route TEXT names, else USUAL; *REST: what is left to ask */
int  ai_called(struct buf *b, int route);           /* what people call the AI of ROUTE, its title and its names, added to B as JSON strings, commas between and each once: how many */
int  ai_names(struct buf *b);                       /* the same of all (direct_known.h) */
int  live_of(int route);                    /* its "live" settings while that is switched on, else -1 */
int  live_flag(int route, const char *key);

/* J's OBJ KEY into OUT, "" for none.  -1: longer than CAP - 1, or (PLAIN) not printable ASCII without spaces */
int  conf_take(const struct json *j, int obj, const char *key, int plain, char *out, size_t cap);

#endif
