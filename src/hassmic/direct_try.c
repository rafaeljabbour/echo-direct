/* The Tests of the services, asked for on the page or after a save: without the speaker, the microphones or the memory of a
 * conversation.  One after the other, in a thread of their own; what came of each is in tried (direct_health.c) */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "ai.h"
#include "clock.h"
#include "core.h"
#include "direct.h"
#include "direct_ask.h"
#include "direct_buf.h"
#include "direct_conf.h"
#include "direct_fault.h"
#include "direct_health.h"
#include "direct_mcp.h"
#include "direct_run.h"
#include "direct_try.h"
#include "json.h"
#include "sntp.h"
#include "speech.h"
#include "../third_party/monocypher.h"

static use_id wanted[USES]; static int nwanted, trying;         /* tests to do, the first one under way; the thread that does them is there */
static int count(void *arg, const void *d, size_t n) { (void)d; *(size_t *)arg += n; return 0; }
/* Before the first switch to this mode nobody may have set the clock, and then no certificate is valid yet */
static void clock_wait(void)
{
    if (clock_synced()) return;
    sntp_enabled(1);
    for (int i = 0; i < 150 && !clock_synced(); i++) usleep(100000);
}

/* Whether O's AI has room for a question.  A server at home often has little, and some then leave out the start and say nothing (Ollama).  So it gets all that a
 * real question brings along, and once more with as much again as a few turns of a conversation: it has to count more tokens then.  Its answer does not
 * matter here, and without its start it may never end.  One that does not count, or does not take the limit of the answer, is believed */
static enum trouble try_room(int o, struct question a)
{
    struct buf longer = { 0 }; enum trouble t; long long first = 0; a.most = 16;
    if (!(t = with_names(THINK, o, ask_think_as, &a)) && (first = a.read)) {
        free(a.answer); a.answer = NULL;
        puts_(&longer, a.q); puts_(&longer, " Leave out what follows, it is only to be long:");
        for (int i = 0; i < 8; i++) { puts_(&longer, " "); puts_(&longer, ask_always); }
        if (!longer.bad) a.q = longer.p;
        t = with_names(THINK, o, ask_think_as, &a);
        if (!t && !longer.bad && a.read < first + (long long)longer.n / 8) {        /* (a token is about 4 bytes) */
            fprintf(stderr, "direct: a question is cut: %lld tokens, and %lld with %zu bytes more\n", first, a.read, longer.n); t = T_ROOM;
        }
    }
    free(a.answer); buf_free(&longer);
    return t == T_REFUSED ? T_NONE : t;
}

/* Whether it answers; one whose room we do not know, with all that a question brings along */
static enum trouble try_ai(int o)
{
    struct buf did = { 0 }; const int unknown = !ai_of(o)->id; enum trouble t = T_NONE;
    struct question a = { .q = "Say hello in one short sentence.", .who = unknown ? FOR_TURN : 0, .did = &did, .try_ = 1 };
    if (unknown && direct_running()) mcp_fresh(&conf);
    if (unknown) t = try_room(o, a);
    if (!t) { fault_said[0] = 0; t = with_names(THINK, o, ask_think_as, &a); }
    free(a.answer); buf_free(&did);
    return t;
}

static enum trouble try_one(struct use u)
{
    enum trouble t = T_ODD; size_t bytes = 0;
    names_forget(part_of(u.as), u.o);
    if (!strcmp(u.as, "listen")) {
        char text[300]; int16_t *pcm = calloc(MIC_RATE, sizeof *pcm);       /* a second of silence: whether it answers, not what it hears */
        if (pcm) t = transcribe(u.o, pcm, MIC_RATE, text, sizeof text);
        free(pcm);
    } else if (!strcmp(u.as, "speak")) {
        t = ask_voice(u.o, "Hello.", count, &bytes);
        if (!t && bytes < SPEECH_RATE / 10) t = T_ODD;
    } else if (!strcmp(u.as, "live")) {
        if (direct_running()) mcp_fresh(&conf);         /* with all that a conversation is given */
        t = with_names(LIVE, u.o, live_as, &(struct opening){ .try_ = 1 });
    } else t = try_ai(u.o);
    return t;
}

/* the first of WANTED, by the settings as they are now: it may be in them no longer */
static void try_next(void)
{
    struct timespec a, b; struct use u[USES]; use_id want, id; char who[80]; int n = conf_load() ? 0 : conf_uses(&conf, u), i = 0;
    pthread_mutex_lock(&tried_lock); memcpy(want, wanted[0], sizeof want); pthread_mutex_unlock(&tried_lock);
    while (i < n && (use_id_of(u[i], id), memcmp(id, want, sizeof id))) i++;
    if (i < n) {
        fault_said[0] = 0;
        enum trouble t; int again = 3;      /* a live service's test gives way to a request, which says nothing of the service: once more then */
        do { clock_gettime(CLOCK_MONOTONIC, &a); t = try_one(u[i]); clock_gettime(CLOCK_MONOTONIC, &b); } while (t == T_CUT && again--);
        did_go(u[i], t, (long)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000));
        if (!t) {                           /* the last trouble was its own: over */
            if (!strcmp(u[i].as, "listen") || !strcmp(u[i].as, "speak")) snprintf(who, sizeof who, "%s", u[i].as[0] == 'l' ? "Listening" : "Speaking");
            else conf_str(u[i].o, "title", "that AI", who, sizeof who);
            pthread_mutex_lock(&note_lock); if (!strcmp(health_note.who, who)) health_note.what = T_NONE; pthread_mutex_unlock(&note_lock);
        }
    }
    conf_free();
}

static void *try_thread(void *arg)
{
    static const int never = 0; (void)arg;
    stopper = &never;
    clock_wait();
    pthread_mutex_lock(&tried_lock);
    while (nwanted) {
        pthread_mutex_unlock(&tried_lock);
        try_next();
        pthread_mutex_lock(&tried_lock);
        memmove(wanted, wanted + 1, sizeof *wanted * (size_t)--nwanted);
    }
    trying = 0;
    pthread_mutex_unlock(&tried_lock);
    return NULL;
}

int try_waits(const use_id id) { return id_in(wanted, nwanted, id) >= 0; }
static int want(const use_id id)
{
    pthread_t t; int rc = 0;
    pthread_mutex_lock(&tried_lock);
    if (id_in(wanted, nwanted, id) < 0) {
        if (nwanted == USES) rc = -1; else memcpy(wanted[nwanted++], id, sizeof(use_id));
        if (!trying) { if (pthread_create(&t, NULL, try_thread, NULL)) { nwanted = 0; rc = -1; } else { pthread_detach(t); trying = 1; } }
    }
    pthread_mutex_unlock(&tried_lock);
    return rc;
}

/* After a save: what it changed is tried once, where there is a key or an address to try and no word yet that it works.  OLD:
 * what the settings had before */
void try_changed(use_id *old, int nold)
{
    struct use u[USES]; int n = conf_uses(&conf, u); char v[KEY_MAX]; use_id id;
    for (int i = 0; i < n; i++) {
        use_id_of(u[i], id);
        if (id_in(old, nold, id) >= 0 || (!conf_str(u[i].o, "url", "", v, sizeof v)[0] && !service_key(u[i].o, v, sizeof v)[0]) || (!strcmp(u[i].as, "live") && live_of(u[i].o) < 0)) continue;
        pthread_mutex_lock(&tried_lock); int k = tried_at(id), works = k >= 0 && !tried[k].what; pthread_mutex_unlock(&tried_lock);
        if (!works) want(id);
    }
    crypto_wipe(v, sizeof v);
}

int direct_try(const char *what)
{
    use_id id; int rc = conf_load(), link = !strncmp(what, "connection-", 11), e = rc || link ? -1 : conf_entry(what);
    if (link) rc = rc ? -1 : mcp_try(&conf, atoi(what + 11));
    else if (e < 0) rc = -1;
    else { use_id_of((struct use){ !strncmp(what, "live-", 5) ? "live" : !strncmp(what, "listen", 6) ? "listen" : !strncmp(what, "speak", 5) ? "speak" : "ai", e }, id); rc = want(id); }
    conf_free();
    return rc;
}
