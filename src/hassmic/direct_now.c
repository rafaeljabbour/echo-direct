/* One line under the clock of an Echo with a screen: what waits for the user, and what works, at the programs that connected themselves
 * ("shop waits for you · 2 are working": the coding agents, desk/desk.py).  A program tells names and nothing else, and when they change
 * (direct_serve.c, "notifications/now"); the words are the Echo's own, in the language spoken here (direct_own_words.h).
 *
 * Beside that it tells what it had the speaker ask aloud and still waits for ("asked"), which an AI is told with a question by voice (tools_now): one that does not
 * know of it took "don't let it do that" for the music.  Of that a program gives only a kind out of `kinds` and two times; the words are ours.
 *
 * And it tells what somebody may call by name now ("names": projects whose agents run or ran a little while ago), which the service that hears is told (direct_known.h):
 * else "docs" is heard as "dogs" before anything was set up.  The list of tools, which every request to an AI begins with, stays as it is.
 *
 * It must not say what is so no more.  So it is worth as much as the program's place at the Echo (direct_held.c): a computer that
 * sleeps or left holds none, and its names go with that.  One that comes back tells anew.  A name is a stranger's text: cut, and never more than a name */
#include "direct_now.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "direct_held.h"
#include "direct_known.h"
#include "direct_limit.h"
#include "direct_mcp.h"
#include "direct_own.h"
#include "screen.h"

#define NAME_LETTERS 24                     /* of a name: the words after it have to fit, too */
#define NAMES 32                            /* of a program's, that somebody may say: the first it tells */

#define ASKED 4                             /* things a program waits for at once */
#define ASKED_S (30 * 60)                   /* the longest it does */
#define TOLD_LATE_MS 2000                   /* a program says "ago" in whole seconds, and a moment after its words began */

static const struct { const char *kind, *words; } kinds[] = {
    { "permission", "for a permission" }, { "choice", "to choose one of several answers" }, { "answer", "a question that is answered in words" }, { "task", "whether a task shall start" },
};
struct asked { int kind; long long at, until; };      /* kind: its place in `kinds`, and one more; 0 none */
struct some { char first[4 * NAME_LETTERS + 4]; int n; };       /* names: how many, and the first */
static struct told { char by[64]; struct some waits, works; struct asked asked[ASKED]; char name[NAMES][2 * KNOWN_LONG]; } told[MCP_CONNS];        /* name: cut where far too long, which direct_known.c leaves out */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* before those of direct_held.c, direct_own.c and the screen */

static struct told *told_by(const char *by) { for (int i = 0; i < MCP_CONNS; i++) if (!strcmp(told[i].by, by)) return &told[i]; return NULL; }      /* (lock) */
static void take(const struct json *j, int list, struct some *s)
{
    char name[200]; memset(s, 0, sizeof *s);
    JSON_EACH(j, list, k) {
        if (json_type(j, k) != J_STR || !json_str(j, k, name, sizeof name) || !name[0] || s->n++) continue;
        size_t n = 0; for (int letters = 0; name[n] && letters < NAME_LETTERS; letters++) do n++; while (((unsigned char)name[n] & 0xC0) == 0x80 && n < sizeof s->first - 4);
        snprintf(s->first, sizeof s->first, "%.*s%s", (int)n, name, name[n] ? "\xe2\x80\xa6" : "");
    }
}
static void take_asked(const struct json *j, int list, struct asked *a)
{
    int n = 0; const long long now = limit_now(); memset(a, 0, ASKED * sizeof *a);
    JSON_EACH(j, list, k) {
        const long long ago = json_int(j, json_get(j, k, "ago"), 0), left = json_int(j, json_get(j, k, "for"), 0); int kind = 0;
        for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) if (json_streq(j, json_get(j, k, "kind"), kinds[i].kind)) kind = (int)i + 1;
        if (kind && n < ASKED && ago >= 0 && ago <= ASKED_S && left > 0) a[n++] = (struct asked){ kind, now - ago * 1000, now + (left < ASKED_S ? left : ASKED_S) * 1000 };
    }
}
static void add(struct some *all, const struct some *s) { if (!all->n) *all = *s; else all->n += s->n; }
static void take_names(const struct json *j, int list, struct told *t)
{
    int n = 0; memset(t->name, 0, sizeof t->name);
    JSON_EACH(j, list, k) if (n < NAMES && json_type(j, k) == J_STR && json_str(j, k, t->name[n], sizeof *t->name) && t->name[n][0]) n++;
}

int now_names(struct buf *b)
{
    int n = 0;
    pthread_mutex_lock(&lock);
    int there[MCP_CONNS]; for (int i = 0; i < MCP_CONNS; i++) there[i] = told[i].by[0] && held_there(told[i].by);
    for (int k = 0; k < NAMES; k++) for (int i = 0; i < MCP_CONNS; i++)        /* (the programs take turns, so that one with many keeps none of another's out) */
        if (there[i] && told[i].name[k][0]) { puts_(b, n++ ? "," : ""); put_json(b, told[i].name[k]); }
    pthread_mutex_unlock(&lock);
    return n;
}

void now_show(void)
{
    struct some waits = { .n = 0 }, works = { .n = 0 }; char marked[OWN_MAX] = "", quiet[OWN_MAX] = "", n[12];
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MCP_CONNS; i++) if (told[i].by[0] && held_there(told[i].by)) { add(&waits, &told[i].waits); add(&works, &told[i].works); }
    if (waits.n == 1) own_say(marked, sizeof marked, OWN_NOW_WAITS, waits.first, NULL);
    else if (waits.n) { snprintf(n, sizeof n, "%d", waits.n - 1); own_say(marked, sizeof marked, OWN_NOW_WAIT, waits.first, n); }
    if (works.n == 1) own_say(quiet, sizeof quiet, OWN_NOW_WORKS, works.first, NULL);
    else if (works.n) { snprintf(n, sizeof n, "%d", works.n); own_say(quiet, sizeof quiet, OWN_NOW_WORK, n, NULL); }
    screen_note(marked, quiet);
    pthread_mutex_unlock(&lock);
}

void now_asked(struct buf *b)
{
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MCP_CONNS; i++) for (int k = 0; k < ASKED; k++) {
        const struct asked *a = &told[i].asked[k]; const long long now = limit_now();
        if (!a->kind || now >= a->until || !held_there(told[i].by) || held_spoke(told[i].by) < a->at - TOLD_LATE_MS) continue;      /* (what the Echo did not say yet, nobody was asked) */
        const long long n = (now - a->at) / 60000;       /* (no seconds: a live conversation is told whenever the words are other ones) */
        if (n) putf(b, " %lld minute%s ago the user heard ", n, n == 1 ? "" : "s"); else puts_(b, " Just now the user heard ");
        put_json(b, told[i].by);
        putf(b, " ask them %s, and may be answering it.", kinds[a->kind - 1].words);
    }
    pthread_mutex_unlock(&lock);
}

void now_told(const char *by, const struct json *j, int params)
{
    pthread_mutex_lock(&lock);
    struct told *t = told_by(by); if (!t) t = told_by("");
    const int waits = json_get(j, params, "waits"), works = json_get(j, params, "works"), names = json_get(j, params, "names"), asked = json_get(j, params, "asked");      /* (what it leaves out is as it was) */
    if (t) snprintf(t->by, sizeof t->by, "%s", by);
    if (t && (waits >= 0 || works >= 0 || names >= 0 || asked < 0)) { take(j, waits, &t->waits); take(j, works, &t->works); take_names(j, names, t); }
    if (t && asked >= 0) take_asked(j, asked, t->asked);
    pthread_mutex_unlock(&lock);
    now_show();
}

void now_forget(const char *by)
{
    pthread_mutex_lock(&lock); struct told *t = by[0] ? told_by(by) : NULL; if (t) memset(t, 0, sizeof *t); pthread_mutex_unlock(&lock);
    now_show();
}
