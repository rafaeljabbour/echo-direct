/* How an AI is asked, in turns.  A way (ai_<way>.c) stands for an interface, not for a model: what the model is called is
 * handed to it, and it knows none.  Which service has which way is said in ai.c, and nowhere else.  A way only writes and reads JSON:
 * the request, the tools and what is done after a refusal are direct_ask.c's, the same for all */
#ifndef AI_H
#define AI_H
#include "direct_buf.h"
#include "direct_models.h"
#include "direct_tools.h"
#include "direct_wire.h"
#include "json.h"

/* A tool the AI uses.  args: a JSON object as text.  told: what came of it, NULL: not run yet.  say: what it wants said once that is done (direct_tools.h tools_answer), NULL nothing */
struct ai_use { char *id, *name, *args, *told, *say; };
/* What came of a request.  text: to be said, empty while it uses tools.  own: its turn as it wrote it, for the conversation.  refused: it
 * will not answer this one.  cut: it had to stop before its end, at a limit.  ended: it says that it came to its end by itself; without text it had nothing to say.  read: the tokens it says the request had, 0: it does not say.
 * mixed: what it thought stood before the answer without a beginning of its own, and only its end told them apart */
struct ai_said { int refused, cut, ended, mixed, n; long long read; struct ai_use *use; struct buf text, own; };
void ai_free(struct ai_said *s);
/* one more use; 0, or -1: no memory */
int  ai_add(struct ai_said *s, char *id, char *name, char *args, char *told);      /* takes the four, which are malloc's, also when it fails.  id and args may be missing (NULL), told: not run yet */

/* effort: how long to think, "" the model's own choice.  about: the instructions.  talk: the conversation, items with commas between.
 * tools: the inside of an array in the way's style, empty: none.  last: it may use no more, and has to answer.
 * most: the tokens it may write, 0: as usual.  along: the answer is read while it is written */
struct ai_ask { const char *model, *effort, *about; const struct buf *talk, *tools; int last, most, along; };

/* An answer that is still being written.  part() puts the same together in WHOLE as would have come at once, so that read() alone says what it means.  text: the
 * words of the answer so far, none of what it thought or said on the way.  sure: it uses no tool after them, which a way may know only at its end.  done: WHOLE is there */
struct ai_call { long long at; char *id; struct buf name, args, more; };
struct ai_part {
    struct buf whole, text; int sure, done;
    int kind; struct buf words, sign; struct ai_call *call; int calls;      /* the way's own, for what is not complete yet */
};
void ai_part_free(struct ai_part *p);

struct ai_way {
    const char *path, *auth, *const *headers;
    enum tool_style tools;
    void (*body)(struct buf *b, const struct ai_ask *a);
    void (*read)(const struct json *j, struct ai_said *s);
    int (*part)(const struct json *j, struct ai_part *p);      /* one more event of an answer.  -1, or where J says that the service gave up, and why */
    const char *words;                      /* the type of a part of a message that is words: a message may have several.  NULL: it is one string */
    int mixes;                              /* what a model thought may stand in the text (`mixed`), depending on the server */
    /* added to a conversation: that the AI used these (for what it did earlier, whichever AI it was), and what they told */
    void (*used)(struct buf *talk, const struct ai_use *u, int n);
    void (*told)(struct buf *talk, const struct ai_use *u, int n);
};
#define CLAUDE_VERSION "anthropic-version: 2026-10-21"      /* of its API */
struct ai_service {
    const char *id;                         /* its name in catalog.json, which has its address; NULL: any other that speaks so */
    const char *api;                        /* what the settings say it speaks, "anthropic" or "openai" */
    const struct ai_way *way;
    const char *effort, *least;             /* the usual effort where the catalog says none, "" the model's own; the one for a model that refuses it */
    const struct model_list *list;
};
const struct ai_service *ai_at(const char *api, const char *base);     /* never NULL */
/* What the settings' API stands for: itself where a row has it, else the first row's, which is also what an entry without one speaks.  The catalog has
 * a service of that name, whose address is the one of an entry without an address */
const char *ai_api(const char *api);

/* for the ways, and the same in all of them */
void ai_message(struct buf *talk, const char *role, const char *text);
void ai_question(struct buf *talk, const struct ai_way *way, const char *q, const char *now);        /* the user's Q, and NOW (direct_tools.h tools_now) apart from it, "" none */
void ai_comma(struct buf *b);               /* before one more item */
int  ai_say(struct ai_said *s, const struct json *j, int t);    /* a string to be said; 1: there was one */
void ai_put(struct buf *b, const struct json *j, int t);        /* the same, added to B */

/* An answer read while it is written (ai_along.c).  What P and BODY point to has to stay until ai_whole(); P's times are not looked at but for connect_s, nor its stop: whoever asks
 * looks how long it has been silent, and ends it with ai_whole().  NULL: no memory */
struct ai_along;
struct ai_along *ai_along(const struct ai_way *way, const struct post *p, const struct buf *body);
int ai_look(struct ai_along *c, struct buf *text, int *sure, long *silent_ms, int ms);       /* TEXT so far, waiting MS at most for more than is in it.  1: it is over */
int ai_whole(struct ai_along *c, struct buf *out, struct fault *f);        /* the end of it, C is gone.  As wire_post, with all of the answer in OUT; F FAULT_CUT: it was not over */
#endif
