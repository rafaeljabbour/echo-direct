/* How an AI is asked, in turns.  A way (ai_<way>.c) stands for an interface, not for a model: what the model is called is
 * handed to it, and it knows none.  Which service has which way is said in ai.c, and nowhere else.  A way only writes and reads JSON:
 * the request, the tools and what is done after a refusal are proto_direct.c's, the same for all */
#ifndef AI_H
#define AI_H
#include "direct_buf.h"
#include "direct_models.h"
#include "direct_tools.h"
#include "json.h"

/* A tool the AI uses.  args: a JSON object as text.  told: what came of it, NULL: not run yet */
struct ai_use { char *id, *name, *args, *told; };
/* What came of a request.  text: to be said, empty while it uses tools.  own: its turn as it wrote it, for the conversation.  refused: it
 * will not answer this one.  cut: it had to stop before its end, at a limit.  read: the tokens it says the request had, 0: it does not say */
struct ai_said { int refused, cut, n; long long read; struct ai_use *use; struct buf text, own; };
void ai_free(struct ai_said *s);
/* one more use; 0, or -1: no memory */
int  ai_add(struct ai_said *s, char *id, char *name, char *args, char *told);      /* takes the four, which are malloc's, also when it fails.  id and args may be missing (NULL), told: not run yet */

/* effort: how long to think, "" the model's own choice.  about: the instructions.  talk: the conversation, items with commas between.
 * tools: the inside of an array in the way's style, empty: none.  last: it may use no more, and has to answer.
 * most: the tokens it may write, 0: as usual */
struct ai_ask { const char *model, *effort, *about; const struct buf *talk, *tools; int last, most; };

struct ai_way {
    const char *path, *auth, *const *headers;
    enum tool_style tools;
    void (*body)(struct buf *b, const struct ai_ask *a);
    void (*read)(const struct json *j, struct ai_said *s);
    /* added to a conversation: that the AI used these (for what it did earlier, whichever AI it was), and what they told */
    void (*used)(struct buf *talk, const struct ai_use *u, int n);
    void (*told)(struct buf *talk, const struct ai_use *u, int n);
};
#define CLAUDE_VERSION "anthropic-version: 2026-10-21"      /* of its API */
struct ai_service {
    const char *id;                         /* its name in catalog.json */
    const char *api, *base;                 /* what the settings say it speaks, "anthropic" or "openai"; its address, NULL: any other that speaks so */
    const struct ai_way *way;
    const char *effort, *least;             /* the usual effort, "" the model's own; the one for a model that refuses it */
    const struct model_list *list;
};
const struct ai_service *ai_at(const char *api, const char *base);     /* never NULL */
void ai_services(struct buf *b);            /* for the settings page: [{id, goes_to, think}], those with an address */
const char *ai_url(const char *api);        /* where that is, unless the settings say */

/* for the ways, and the same in all of them */
void ai_message(struct buf *talk, const char *role, const char *text);
void ai_comma(struct buf *b);               /* before one more item */
int  ai_say(struct ai_said *s, const struct json *j, int t);    /* a string to be said; 1: there was one */
#endif
