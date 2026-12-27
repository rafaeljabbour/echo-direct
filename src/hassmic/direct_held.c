/* A connection to a program that the Echo cannot reach, but that reaches the Echo: one behind a firewall, in a virtual machine, on a
 * guest network.  The program holds a request open at the Echo's door ("wait", direct_serve.c).  What a connection asks of it
 * (direct_mcp.c) is the answer to that request, and the program's answer comes as a request of its own.  So the messages are
 * those of any connection, and only their way differs.
 *
 * It is the long poll of others who sit behind a firewall: Telegram's getUpdates ("Timeout in seconds for long polling",
 * core.telegram.org/bots/api#getupdates), and MCP's own way from a server to its client until 2025-11-25, where the answer is
 * a POST that gets "202 Accepted" (modelcontextprotocol.io/specification/2025-11-25/basic/transports).
 *
 * A program is not trusted: it has one wait at a time, a wait ends by itself, a request waits for its answer no longer than
 * whoever asks says, and there are ASKS of them at most.  No thread of its own */
#include "direct_held.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "direct_limit.h"
#include "direct_mcp.h"

#define ASKS 8                              /* requests under way at once, to all programs */
#define WAIT_MS 30000                       /* a wait; tests: HASSMIC_HELD_WAIT_MS */
#define THERE_MS 5000                       /* between two waits it is still there */
#define LOOK_MS 250                         /* how often a wait looks whether its program still waits */

enum { FREE, ASKED, TAKEN, ANSWERED, LEFT };      /* LEFT: taken by a program that is ours no more, so no answer will come */
static struct ask { char name[64]; int id, state; const char *body; struct buf answer; } asks[ASKS];
static struct seat { char name[64]; unsigned turn; int waits; long long seen; } seats[MCP_CONNS];     /* seen: when its last wait ended, 0 never */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t changed; static pthread_once_t once = PTHREAD_ONCE_INIT;
static void init(void) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(&changed, &a); pthread_condattr_destroy(&a); }

static void nap(long long until)            /* (lock) until something changes, UNTIL at the latest, and never longer than LOOK_MS */
{
    long long now = limit_now(), t = until < now + LOOK_MS ? until : now + LOOK_MS; struct timespec ts = { (time_t)(t / 1000), (long)(t % 1000 * 1000000) };
    if (t > now) pthread_cond_timedwait(&changed, &lock, &ts);
}
static struct seat *seat_of(const char *name, int make)     /* (lock) */
{
    struct seat *free_ = NULL;
    for (int i = 0; i < MCP_CONNS; i++) { if (!strcmp(seats[i].name, name)) return &seats[i]; if (!seats[i].name[0] && !free_) free_ = &seats[i]; }
    if (make && free_) snprintf(free_->name, sizeof free_->name, "%s", name);
    return make ? free_ : NULL;
}
static int there(const struct seat *s) { return s && (s->waits || (s->seen && limit_now() - s->seen < THERE_MS)); }      /* (lock) */

int held_sit(const char *name, unsigned *turn)
{
    pthread_once(&once, init); pthread_mutex_lock(&lock);
    struct seat *s = name[0] ? seat_of(name, 1) : NULL; int back = s && !there(s);
    if (s) { *turn = ++s->turn; s->waits = 1; pthread_cond_broadcast(&changed); } else *turn = 0;
    pthread_mutex_unlock(&lock);
    return back;
}

void held_wait(const char *name, unsigned turn, int (*gone)(void *arg), void *arg, struct buf *out)
{
    const char *e = getenv("HASSMIC_HELD_WAIT_MS"); long long end = limit_now() + (e ? atoll(e) : WAIT_MS); int n = 0;
    pthread_mutex_lock(&lock);
    struct seat *s = seat_of(name, 0);
    while (s && s->turn == turn) {
        pthread_mutex_unlock(&lock); int left = gone && gone(arg); pthread_mutex_lock(&lock);       /* (first: nothing is given to one that has hung up) */
        if (left || s->turn != turn) break;
        for (int i = 0; i < ASKS; i++) if (asks[i].state == ASKED && !strcmp(asks[i].name, name)) { if (n++) puts_(out, ","); puts_(out, asks[i].body); asks[i].state = TAKEN; }
        if (n || !gone || limit_now() >= end) { pthread_cond_broadcast(&changed); break; }
        nap(end);
    }
    if (s && s->turn == turn) { s->waits = 0; s->seen = gone ? limit_now() : 0; }
    pthread_mutex_unlock(&lock);
}

void held_answer(const char *name, long long id, const char *body)
{
    pthread_mutex_lock(&lock);
    for (int i = 0; i < ASKS; i++) if (asks[i].state == TAKEN && asks[i].id == id && id && !strcmp(asks[i].name, name)) {
        puts_(&asks[i].answer, body); asks[i].state = ANSWERED; pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&lock);
}

int held_there(const char *name) { pthread_mutex_lock(&lock); int is = there(seat_of(name, 0)); pthread_mutex_unlock(&lock); return is; }

void held_end(const char *name)
{
    pthread_once(&once, init); pthread_mutex_lock(&lock);
    struct seat *s = seat_of(name, 0);
    if (s) { unsigned turn = s->turn + 1; memset(s, 0, sizeof *s); s->turn = turn; }      /* (its wait ends, and what is asked of it sees that it is gone) */
    for (int i = 0; i < ASKS; i++) if (asks[i].state == TAKEN && !strcmp(asks[i].name, name)) asks[i].state = LEFT;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

int held_ask(const char *name, const char *body, int id, long long end, const volatile int *stop, struct buf *out, int *sent, char *why, size_t cap)
{
    struct ask *a = NULL; int rc = -1;
    pthread_once(&once, init); pthread_mutex_lock(&lock);
    for (int i = 0; i < ASKS && !a; i++) if (asks[i].state == FREE) a = &asks[i];
    if (!there(seat_of(name, 0))) snprintf(why, cap, "it is not connected to the Echo at the moment");
    else if (!a) snprintf(why, cap, "too much is asked of the connected programs at once");
    else {
        snprintf(a->name, sizeof a->name, "%s", name); a->id = id; a->body = body; a->state = ASKED; pthread_cond_broadcast(&changed);
        while (a->state != ANSWERED && a->state != LEFT && (id || a->state == ASKED) && limit_now() < end && !stop_is(stop) && (a->state == TAKEN || there(seat_of(name, 0)))) nap(end);
        *sent = a->state != ASKED; rc = a->state == ANSWERED || (!id && *sent) ? 0 : -1;
        if (rc) snprintf(why, cap, *sent ? "it took the request and did not answer in time" : "it is not connected to the Echo at the moment");
        else if (id) { *out = a->answer; memset(&a->answer, 0, sizeof a->answer); }
        buf_free(&a->answer); memset(a, 0, sizeof *a);
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
