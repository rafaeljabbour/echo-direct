#include "direct_talk.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct.h"
#include "direct_limit.h"
#include "direct_notes.h"
#include "direct_wire.h"
#include "json.h"

#define TURNS 20                            /* earlier questions and answers sent along.  (With few, Claude saw answers of its own whose start was gone, and took them back as made up) */
#define FORGET_S 1800                       /* what was said is sent along that long after the last of it: somebody who cooks asks for the next step after ten minutes */
#define LEARN_S 300                         /* and that long after it, what people said is looked through (talk_over) */
#define LEARN_MAX 6000                      /* bytes of what people said, waiting to be looked through */
#define DID_MAX 32000                       /* bytes of what the tools told, sent along.  Whole or not at all: an AI that finds only the beginning takes its own words for made up */

/* What was said in the last half hour, in turns or live.  Kept in memory only.  turn_lock: a leaf, but for the memory's own */
static pthread_mutex_t turn_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { char *q, *did, *a; int home; } turn[TURNS]; static int turns; static time_t turn_at;     /* did: the inside of an array, as tools_did writes it; home: said to an AI at home, so only such a one gets it */
static void forget(int n)                   /* the N oldest; turn_lock held */
{
    for (int i = 0; i < n; i++) { free(turn[i].q); free(turn[i].did); free(turn[i].a); }
    memmove(turn, turn + n, (size_t)(turns - n) * sizeof *turn); turns -= n;
}
static void expire(void) { if (turns && mono() - turn_at > patience(FORGET_S) / 1000) forget(turns); }      /* turn_lock held */
/* DID as the conversation keeps it: without what a tool told that strangers wrote (tools_did's "outside").  Such text is for the question that read it, in which
 * the tools take care (direct_tools.c tools_run); no later question, with every tool open again, finds it here.  That the tool was used stays, with a
 * note, "gone", of why the rest is not here (put_done): it can use it again.  To be freed; NULL: no memory, or not what tools_did writes */
#define GONE "it is from outside and not kept: use the tool again if you need more of it"
/* And one asked for after such text was read (tools_did's "after"): what was asked of it may be the text's words as well, and what it told may repeat them */
#define AFTER "it was used after text from outside was read: what was asked of it and what it told are not kept"
/* And what a tool measured (tools_did's "now"): asked again, an AI that finds the number here says it once more, however long ago it was read (2026-12-27, "how bright is it in my room now?") */
#define THEN "that was so at that moment only: use the tool again for how it is now"
static char *did_kept(const char *did)
{
    struct buf all = { 0 }, kept = { 0 }; struct json j = { 0 };
    puts_(&all, "["); puts_(&all, did); puts_(&all, "]");
    if (all.bad || json_parse(&j, all.p, all.n)) kept.bad = 1;
    else JSON_EACH(&j, 0, k) {
        const int after = json_bool(&j, json_get(&j, k, "after"), 0), outside = json_bool(&j, json_get(&j, k, "outside"), 0), whole = !after && !outside && !json_bool(&j, json_get(&j, k, "now"), 0), t = whole ? k : after ? -1 : json_get(&j, k, "args");
        char *name = wire_string(&j, json_get(&j, k, "name"));
        puts_(&kept, kept.n ? "," : "");
        if (!whole) { puts_(&kept, "{\"name\":"); put_json(&kept, name ? name : ""); puts_(&kept, ",\"args\":"); }
        if (t >= 0) put(&kept, j.s + j.t[t].start, (size_t)(j.t[t].end - j.t[t].start)); else puts_(&kept, "{}");
        if (!whole) puts_(&kept, after ? ",\"gone\":\"" AFTER "\"}" : outside ? ",\"gone\":\"" GONE "\"}" : ",\"gone\":\"" THEN "\"}");
        free(name);
    }
    json_free(&j); buf_free(&all);
    if (kept.bad) { buf_free(&kept); return NULL; }
    return kept.p ? kept.p : strdup("");
}
int talk_did_outside(const char *did)
{
    struct buf all = { 0 }; struct json j = { 0 }; int any = 0;
    puts_(&all, "["); puts_(&all, did ? did : ""); puts_(&all, "]");
    if (!all.bad && !json_parse(&j, all.p, all.n)) JSON_EACH(&j, 0, k) any |= json_bool(&j, json_get(&j, k, "outside"), 0);
    json_free(&j); buf_free(&all);
    return any;
}
/* A turn, in turns or live, is remembered once something was said or done for it.  DID: what was done, NULL nothing; A: what
 * was said, "" nothing.  Without what was done, an AI asked again does it again */
void talk_remember(const char *q, const char *did, const char *a, int home)
{
    if (!a[0] && !(did && did[0])) return;
    if (!q[0]) q = "(not understood)";      /* (neither may be empty: Claude refuses such a message) */
    if (!a[0]) a = "(interrupted before anything was said)";
    pthread_mutex_lock(&turn_lock);
    expire();
    if (turns == TURNS) forget(1);
    char *kq = strdup(q), *kdid = did_kept(did ? did : ""), *ka = strdup(a);
    if (kq && kdid && ka) { turn[turns].q = kq; turn[turns].did = kdid; turn[turns].home = home; turn[turns++].a = ka; turn_at = mono(); } else { free(kq); free(kdid); free(ka); }
    for (size_t n = 0, i = (size_t)turns; i-- > 0; ) if ((n += strlen(turn[i].did)) > DID_MAX) { forget(i + 1 < (size_t)turns ? (int)i + 1 : (int)i); break; }
    pthread_mutex_unlock(&turn_lock);
}
void talk_went_on(const char *was, const char *now)
{
    char *a = strdup(now);
    pthread_mutex_lock(&turn_lock);
    for (int i = turns; a && i-- > 0; ) if (!strcmp(turn[i].a, was)) { free(turn[i].a); turn[i].a = a; a = NULL; turn_at = mono(); }
    pthread_mutex_unlock(&turn_lock);
    free(a);
}
void talk_forget(void) { pthread_mutex_lock(&turn_lock); forget(turns); pthread_mutex_unlock(&turn_lock); }     /* all turns */

/* What a tool told, as an AI finds it with an older question.  Where it is GONE, in its place stands what the user was told, A, which the conversation holds anyway: an
 * AI that found its answer beside a tool that told nothing took it for made up, and took it back ("I need to correct my last answer", Claude, 2026-12-28).  To be freed */
static char *told_then(char *gone, const char *a)
{
    struct buf b = { 0 };
    puts_(&b, "{\"you_told_the_user\":"); put_json(&b, a); puts_(&b, ",\"the_rest\":"); put_json(&b, gone); puts_(&b, "}"); free(gone);
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}
/* DID (tools_did), what was done for turn I, answered with A, added to TALK, whichever AI did it */
static void put_done(struct buf *talk, const struct ai_way *way, const char *did, const char *a, int i)
{
    struct buf all = { 0 }; struct json j = { 0 }; struct ai_said s = { 0 }; char id[16];      /* (ids are ours, of the nine letters and digits that the strictest service takes) */
    puts_(&all, "["); puts_(&all, did); puts_(&all, "]");
    if (!all.bad && !json_parse(&j, all.p, all.n)) JSON_EACH(&j, 0, k) {
        snprintf(id, sizeof id, "past%02d%03d", i, s.n); char *gone = wire_string(&j, json_get(&j, k, "gone"));
        ai_add(&s, strdup(id), wire_string(&j, json_get(&j, k, "name")), wire_text(&j, json_get(&j, k, "args")), gone ? told_then(gone, a) : wire_string(&j, json_get(&j, k, "told")));
    }
    if (s.n) { way->used(talk, s.use, s.n); way->told(talk, s.use, s.n); }
    json_free(&j); buf_free(&all); ai_free(&s);
}
/* TALK from its start: with EARLIER the last turns that an AI at HOME or not may have, then Q with NOW, and what was DONE for it already.  What was done only where the model takes TOOLS.  Whether there are turns before Q */
int begin_talk(struct buf *talk, const struct ai_way *way, int earlier, int home, int tools, const char *q, const char *now, const struct buf *done)
{
    talk->n = 0;
    if (earlier) {
        pthread_mutex_lock(&turn_lock); expire();
        for (int i = 0; i < turns; i++) if (talk_may(turn[i].home, home)) { ai_message(talk, "user", turn[i].q); if (tools) put_done(talk, way, turn[i].did, turn[i].a, i); ai_message(talk, "assistant", turn[i].a); }
        pthread_mutex_unlock(&turn_lock);
    }
    int before = talk->n != 0;
    ai_question(talk, way, q, now);
    if (tools && done->n) put_done(talk, way, done->p, "", TURNS);
    return before;
}

/* The last turns for a conversation's instructions, which every service takes alike (how, or whether, it takes them as
 * messages of their own differs, and changes) */
void put_turns(struct buf *b, int home)
{
    int some = 0;
    pthread_mutex_lock(&turn_lock); expire();
    for (int i = 0; i < turns; i++) {
        if (!talk_may(turn[i].home, home)) continue;
        if (!some) puts_(b, " The user and you spoke before, in the last half hour. What was said, the oldest first, for when the user comes back to it: [");
        char part[1000]; size_t n = strlen(turn[i].a);          /* a long answer's beginning will do */
        if (n >= sizeof part) n = whole_chars(turn[i].a, sizeof part - 1);
        memcpy(part, turn[i].a, n); part[n] = 0;
        puts_(b, some++ ? ",{\"user\":" : "{\"user\":"); put_json(b, turn[i].q); puts_(b, ",\"you\":"); put_json(b, part);
        if (turn[i].did[0]) { puts_(b, ",\"your_tools\":["); puts_(b, turn[i].did); puts_(b, "]"); }
        puts_(b, "}");
    }
    if (some) puts_(b, "]");
    pthread_mutex_unlock(&turn_lock);
}

static char talked_to[80]; static struct buf to_learn; static time_t learn_at; static int learn_tries;      /* turn_lock: the title of the AI that somebody spoke with last; words that no AI looked through yet, when one does (learn) */
static volatile int *looking;               /* turn_lock: one is at it, and what it finds is wanted: the flag that ends it.  NULL: nobody */
static void unlearned(size_t n)             /* the first N bytes of them are done with; turn_lock held */
{
    if (n >= to_learn.n) { buf_free(&to_learn); to_learn = (struct buf){ 0 }; } else { memmove(to_learn.p, to_learn.p + n, to_learn.n - n + 1); to_learn.n -= n; }
}
void talks_to(const char *title) { pthread_mutex_lock(&turn_lock); snprintf(talked_to, sizeof talked_to, "%s", title); pthread_mutex_unlock(&turn_lock); }
void learn_from(const char *q)       /* Q, somebody's own words, waits with them */
{
    pthread_mutex_lock(&turn_lock);
    if (q[0] && notes_learning(-1)) { puts_(&to_learn, "- "); puts_(&to_learn, q); puts_(&to_learn, "\n"); learn_at = mono() + patience(LEARN_S) / 1000; learn_tries = 0; }
    while (to_learn.n > LEARN_MAX || to_learn.bad) unlearned(to_learn.bad ? to_learn.n : strcspn(to_learn.p, "\n") + 1);
    pthread_mutex_unlock(&turn_lock);
}
/* An AI begins to look through them: a copy into WORDS, and into NAME the title of the one that somebody spoke with last.  STOP ends its looking when they are let go
 * meanwhile (direct_unlearn) */
void learn_take(char *name, size_t cap, struct buf *words, volatile int *stop)
{
    pthread_mutex_lock(&turn_lock); looking = stop;
    snprintf(name, cap, "%s", talked_to); puts_(words, to_learn.p ? to_learn.p : "");
    learn_at = mono() + ((long)patience(LEARN_S) << (learn_tries < 6 ? learn_tries++ : 6)) / 1000;      /* cut or refused: they are kept, and looked through later */
    pthread_mutex_unlock(&turn_lock);
}
/* It is at its end.  DONE: with the first N bytes of them, which go unless they were let go already */
void learn_done(int done, size_t n) { pthread_mutex_lock(&turn_lock); if (done && looking) unlearned(n); looking = NULL; pthread_mutex_unlock(&turn_lock); }
void direct_unlearn(void)
{
    pthread_mutex_lock(&turn_lock); unlearned(to_learn.n);
    if (looking) { stop_set(looking, 1); looking = NULL; }
    pthread_mutex_unlock(&turn_lock);
}
const char *direct_noticed(const char *text, int replaces, int *number)
{
    pthread_mutex_lock(&turn_lock); const char *why = looking ? notes_notice(text, replaces, number) : "the user does not want this to be kept"; pthread_mutex_unlock(&turn_lock);
    return why;
}
int talk_unread(void) { pthread_mutex_lock(&turn_lock); int yes = to_learn.n != 0; pthread_mutex_unlock(&turn_lock); return yes; }
int talk_over(void) { pthread_mutex_lock(&turn_lock); int yes = to_learn.n && mono() >= learn_at; pthread_mutex_unlock(&turn_lock); return yes; }
