/* One line under the clock of an Echo with a screen: what waits for the user, and what works, at the programs that connected themselves
 * ("shop waits for you · 2 are working": the coding agents, desk/desk.py).  A program tells names and nothing else, and when they change
 * (direct_serve.c, "notifications/now"); the words are the Echo's own, in the language spoken here (direct_own_words.h).
 *
 * It must not say what is so no more.  So it is worth as much as the program's place at the Echo (direct_held.c): a computer that
 * sleeps or left holds none, and its names go with that.  One that comes back tells anew.  A name is a stranger's text: cut, and never more than a name */
#include "direct_now.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "direct_held.h"
#include "direct_mcp.h"
#include "direct_own.h"
#include "screen.h"

#define NAME_LETTERS 24                     /* of a name: the words after it have to fit, too */

struct some { char first[4 * NAME_LETTERS + 4]; int n; };       /* names: how many, and the first */
static struct told { char by[64]; struct some waits, works; } told[MCP_CONNS];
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
static void add(struct some *all, const struct some *s) { if (!all->n) *all = *s; else all->n += s->n; }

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

void now_told(const char *by, const struct json *j, int params)
{
    pthread_mutex_lock(&lock);
    struct told *t = told_by(by); if (!t) t = told_by("");
    if (t) { snprintf(t->by, sizeof t->by, "%s", by); take(j, json_get(j, params, "waits"), &t->waits); take(j, json_get(j, params, "works"), &t->works); }
    pthread_mutex_unlock(&lock);
    now_show();
}

void now_forget(const char *by)
{
    pthread_mutex_lock(&lock); struct told *t = by[0] ? told_by(by) : NULL; if (t) memset(t, 0, sizeof *t); pthread_mutex_unlock(&lock);
    now_show();
}
