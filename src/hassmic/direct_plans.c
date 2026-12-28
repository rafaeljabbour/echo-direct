/* All that has a time in direct mode: timers, alarms, reminders and routines, and what the Echo says by itself.
 *
 * It is kept here and in state/direct-timers.json, by the wall clock, so that a restart or a power cut
 * loses none.  A timer rings as Home Assistant's do (core_timer_running, core_timer_finished): the ring's animation,
 * "stop", the button and the screen are main.c's.  So does an alarm (core_alarm_rings), which stays in the file until its ring
 * was ended, with the time that began, so a restart in the middle of it rings on for the rest; it needs no network, no AI and no voice.  Its sound may be a
 * radio station, found when it was set: that needs a network, so where it does not play, the alarm rings by its tone (core_ring_music).  One with a name says it first, if its sound is there in time (names).  A reminder is spoken, a routine is a question
 * kept for later: the AI is asked it when its time comes. */
#include "direct_plans.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "clock.h"
#include "core.h"
#include "direct_own.h"
#include "direct_buf.h"
#include "direct_past.h"
#include "direct_phone.h"
#include "direct_radio.h"
#include "direct_repeat.h"
#include "direct_talk.h"
#include "direct_state.h"
#include "screen.h"
#include "statefile.h"

/* ---------------------------------------------------------------- the time */

#define KEPT_IN "direct-timers.json"         /* the list below */
/* Whether the Echo's time can be gone by.  Set since the start (clock.c), or else no earlier than when the list was last written, which is only done by
 * a right clock: the clock chip ran on through a restart.  After a power cut it does not on an Echo without a battery for it: 1970, until
 * the network has the time again */
static int time_known(void) { char p[300]; struct stat s; state_path(p, sizeof p, KEPT_IN); return clock_synced() || (!stat(p, &s) && time(NULL) >= s.st_mtime); }

void plans_now(struct buf *b)
{
    time_t t = time(NULL); struct tm tm; char s[100];
    if (!time_known()) { puts_(b, "The speaker does not know the current time yet."); return; }
    local_time(t, &tm); strftime(s, sizeof s, "It is %A, %d %B %Y, %H:%M (%Z).", &tm); puts_(b, s);
}

/* ---------------------------------------------------------------- timers and reminders */

static const char *const days[] = { "sun", "mon", "tue", "wed", "thu", "fri", "sat" };       /* (as tm_wday) */
#define ITEMS_MAX 40
#define ASIDE_MAX 8                         /* alerts and notes that wait; one more and the oldest goes */
#define TIMERS_MAX 8                        /* main.c shows and rings that many */
/* What there is to know of each kind.  name: the user's own, which are saved, listed and can be cancelled; NULL: the Echo's, forgotten by a restart.  rings: at its
 * time, else it is said.  ring_s: how late it may begin to ring, later it is said instead.  on_s: how long it rings at most.  late_s: how late anything comes of it at all, for one that
 * was due while the Echo was off; 0: always.  words: what is said, with the text (timed: its time) in its place; none: the text as it is.
 * called: what is said before it rings, of one that the user gave a name.  as: what the Echo's own is called when somebody asks what that was.  silent: without a voice it is not
 * rung for either.  late: what is said in the place of `words` SAID_LATE_S after its time or later, with that time.  keeps: without a voice it rings once and stays, and is said when
 * there is one again, until it is late_s old.  left: when it was due and was not carried out, whole or in part, this is said in its place, with its time: `unsaid` until then, for LEFT_S.  label: its words are no sentence to say but what it is for, a word or two that the tools call "label" */
enum { NO_RING, RINGS_ONCE, RINGS_ON };     /* both stay here until the ring was ended.  Once: a restart ends it too, and nothing waits for it.  On: it rings on after one */
#define SAID_LATE_S 300
#define LABEL 60                            /* bytes of one */
#define AGAIN_S 600                         /* a reminder until it is done: said again so much later, */
#define SAID_MOST 5                         /* so many times in all; as long after the last one it is given up */
#define LEFT_S (12 * 3600)                  /* so long somebody is told that a routine was not carried out; it can be asked for later (past_aside) */
#define UNSAID_S 60                         /* no voice: the next try so much later, twice as long after each, a quarter of an hour at most */
static const struct kind { const char *name; int rings, ring_s, on_s, late_s, timed; enum own words, called; const char *as; int silent; enum own late; int keeps, label; enum own left; } kinds[] = {
    [ITEM_TIMER] = { "timer", .rings = RINGS_ONCE, .late_s = 12 * 3600, .called = OWN_TIMER_DONE, .label = 1 },
    [ITEM_REMINDER] = { "reminder", .late_s = 12 * 3600, .words = OWN_REMINDER, .late = OWN_REMINDER_LATE, .keeps = 1 },
    [ITEM_ROUTINE] = { "routine", .late_s = 15 * 60, .left = OWN_PLANNED_LEFT },       /* what belongs to the morning is not done at noon */
    [ITEM_ALARM] = { "alarm", .rings = RINGS_ON, .ring_s = 10 * 60, .on_s = 3600, .late_s = 12 * 3600, .timed = 1,       /* later than that it wakes nobody in time any more; an hour as a clock radio (Sony's ICF-C1) */
                     .words = OWN_ALARM_MISSED, .called = OWN_ALARM_NAME, .label = 1 },
    [ITEM_ALERT] = { .words = OWN_TWICE, .as = "alert" },
    [ITEM_NOTE] = { .as = "note", .silent = 1 },
    [ITEM_ANNOUNCED] = { .as = "announcement", .silent = 1 },
    [ITEM_PROGRAM] = { .as = "message from a program", .silent = 1 },
};
/* AGAIN: how it comes again, if it does; at MINUTE of the day, which DUE is not on a day whose clocks skip it.  SNOOZED: rings then
 * instead, 0 not; DUE stays, for the next time.  BEGAN: when its ring did, 0 not yet.  RINGS: main.c has it now (not saved).  WITH: an alarm's station, without an id its tone.
 * UNTIL_DONE: a reminder that is said again, by SNOOZED, until somebody ends that as they end a snoozed ring; SAID so many times by now.
 * UNSAID: it rang in the place of its words, which no voice could say, and waits for one; not before LATER, after TRIES of them (neither saved: a restart tries at once) */
struct item { int number; enum item_kind kind; struct repeat again; int minute; unsigned total; time_t due, snoozed, began, later; int rings, home, outside, unsaid, tries, until_done, said; char text[400]; struct tune with; };       /* alerts and notes have numbers below 0, and are due at 0.  home: set through an AI at home (talk_may); outside: its words were given after text from outside (direct_talk.h) */
static struct item items[ITEMS_MAX + ASIDE_MAX]; static int nitems, last_number, last_aside, loaded;     /* items_lock; core_lock may be taken under it, never the other way */
static pthread_mutex_t items_lock = PTHREAD_MUTEX_INITIALIZER;
static struct plans_hooks hook;
static int own(const struct item *t) { return kinds[t->kind].name != NULL; }
static int owns(void) { int n = 0; for (int i = 0; i < nitems; i++) n += own(&items[i]); return n; }

/* It is said, or rings now, or was MISSED_: that with its time.  Of a routine that was carried out its answer is kept, by who has that (proto_direct.c).
 * A program's words are kept without their figures: "say allow 47" is a number that only the room may know, and an AI can look up what is kept here */
static void when(struct buf *b, time_t t);
static void aside(const struct item *t, int missed_)
{
    const struct kind *k = &kinds[t->kind]; char kind[24]; struct buf more = { 0 };
    snprintf(kind, sizeof kind, "%s%s", missed_ ? "missed " : "", k->name ? k->name : k->as);
    if (missed_) { puts_(&more, ",\"its_time\":"); when(&more, t->snoozed ? t->snoozed : t->due); puts_(&more, ",\"why\":\"the speaker was off or busy then, or did not know the time\""); }
    char text[sizeof t->text]; memcpy(text, t->text, sizeof text);
    if (t->kind == ITEM_PROGRAM) for (char *c = text; *c; c++) if (*c >= '0' && *c <= '9') *c = '#';
    past_aside(kind, text, more.bad ? NULL : more.p, t->home, t->outside); buf_free(&more);
}

static time_t at(const struct item *t) { return t->snoozed ? t->snoozed : t->due; }
static int missed(const struct item *t, time_t now) { const struct kind *k = &kinds[t->kind]; return k->rings && k->words && !t->began && now - at(t) > k->ring_s; }
static int one_rings(void) { int n = 0; for (int i = 0; i < nitems; i++) n |= items[i].rings && kinds[items[i].kind].rings == RINGS_ON; return n; }
/* T rings, or was told to ring again a little later.  What is said of it then is said of this ring: it ends or moves, and what comes again stays as it was set */
static int in_its_ring(const struct item *t) { return t->rings || t->snoozed; }
static int hushed(void) { pthread_mutex_lock(&core_lock); int on = core_dnd(-1); pthread_mutex_unlock(&core_lock); return on; }
/* T was not carried out, and that is still to be told: nobody is woken for it */
static int is_left(const struct item *t) { return kinds[t->kind].left && t->unsaid; }
/* T has its time and waits to be said.  What the user planned waits for an alarm that rings: nobody is told the weather before they are awake */
static int to_say(const struct item *t, time_t now) { return at(t) <= now && t->later <= now && (!kinds[t->kind].rings || missed(t, now)) && !(own(t) && one_rings()) && !(is_left(t) && hushed()); }

static struct repeat weekly(int set) { return (struct repeat){ .unit = REPEAT_WEEKS, .every = 1, .days = set }; }
static void again(struct buf *b, const struct repeat *r) { puts_(b, "\""); if (r->unit) repeat_put(b, r); else puts_(b, "once"); puts_(b, "\""); }     /* as set_reminder takes it */
/* Its days alone are kept as ever.  All else is RULE, and no DAYS: a version from before it (December 27, 2026) has it come once, at its right time, and then no more */
static int save(void)
{
    struct buf b = { 0 }; char p[300]; int rc = -1, n = 0;
    puts_(&b, "[");
    for (int i = 0; i < nitems; i++) {
        struct item *t = &items[i];
        if (!own(t) || (t->rings && kinds[t->kind].rings == RINGS_ONCE)) continue;
        putf(&b, "%s\n{\"number\":%d,\"reminder\":%d,\"days\":%d,\"minute\":%d,\"total\":%u,\"due\":%lld,\"snoozed\":%lld,\"began\":%lld,\"home\":%d,\"text\":", n++ ? "," : "", t->number, t->kind, repeat_weekly(&t->again) ? t->again.days : 0, t->minute, t->total, (long long)t->due, (long long)t->snoozed, (long long)t->began, t->home);
        put_json(&b, t->text);
        if (t->again.unit && !repeat_weekly(&t->again)) { puts_(&b, ",\"rule\":"); again(&b, &t->again); }
        if (t->outside) puts_(&b, ",\"outside\":1");
        if (t->unsaid) puts_(&b, ",\"unsaid\":1");
        if (t->until_done) putf(&b, ",\"until_done\":1,\"said\":%d", t->said);
        if (t->with.id[0]) { puts_(&b, ",\"with\":"); radio_put(&b, &t->with); } puts_(&b, "}");
    }
    puts_(&b, "]\n"); state_path(p, sizeof p, KEPT_IN);
    if (!b.bad) rc = statefile_write(p, 0600, b.p, b.n);
    if (rc) fprintf(stderr, "direct: timers not saved: %s\n", strerror(errno));
    buf_free(&b);
    return rc;
}
static void load(void)
{
    char rule[REPEAT_MAX]; size_t n; char *t = state_read(KEPT_IN, &n); struct json j = { 0 };
    if (t && !json_parse(&j, t, n)) JSON_EACH(&j, 0, k) {
        struct item *i = &items[nitems];
        if (owns() == ITEMS_MAX) break;
        memset(i, 0, sizeof *i); i->number = (int)json_int(&j, json_get(&j, k, "number"), 0); int kind = (int)json_int(&j, json_get(&j, k, "reminder"), 0); i->kind = kind >= 0 && kind < (int)(sizeof kinds / sizeof *kinds) && kinds[kind].name ? (enum item_kind)kind : ITEM_REMINDER;
        i->total = (unsigned)json_int(&j, json_get(&j, k, "total"), 0); i->home = json_int(&j, json_get(&j, k, "home"), 0) != 0; i->outside = json_int(&j, json_get(&j, k, "outside"), 0) != 0; i->unsaid = json_int(&j, json_get(&j, k, "unsaid"), 0) != 0;
        i->until_done = json_int(&j, json_get(&j, k, "until_done"), 0) != 0; i->said = (int)json_int(&j, json_get(&j, k, "said"), 0);
        i->due = (time_t)json_int(&j, json_get(&j, k, "due"), 0); json_str(&j, json_get(&j, k, "text"), i->text, sizeof i->text);
        if (i->number <= 0 || i->due <= 0) continue;
        if (!radio_get(&j, json_get(&j, k, "with"), &i->with)) memset(&i->with, 0, sizeof i->with);
        struct tm tm; local_time(i->due, &tm); i->snoozed = (time_t)json_int(&j, json_get(&j, k, "snoozed"), 0); i->began = (time_t)json_int(&j, json_get(&j, k, "began"), 0);
        int old = (int)json_int(&j, json_get(&j, k, "repeat"), 0);      /* (until December 2026: 1 daily, 2 on weekdays, 3 weekly) */
        i->again.days = (int)json_int(&j, json_get(&j, k, "days"), old == 1 ? EVERY_DAY : old == 2 ? WORK_DAYS : old == 3 ? 1 << tm.tm_wday : 0) & EVERY_DAY;
        if (i->again.days) i->again = weekly(i->again.days);
        if (json_str(&j, json_get(&j, k, "rule"), rule, sizeof rule) && !repeat_read(rule, &i->again)) repeat_from(&i->again, &tm);
        i->minute = (int)json_int(&j, json_get(&j, k, "minute"), tm.tm_hour * 60 + tm.tm_min);
        if (i->number > last_number) last_number = i->number;
        nitems++;
    }
    json_free(&j); free(t);
}
static void item_id(const struct item *t, char out[24]) { snprintf(out, 24, "direct-%d", t->number); }
static void show(const struct item *t)      /* on the screen and in "next timer" */
{
    char id[24]; time_t now = time(NULL); item_id(t, id);
    if (t->kind) return;
    pthread_mutex_lock(&core_lock); core_timer_running(id, t->text, t->total, t->due > now ? (unsigned)(t->due - now) : 0, 1); pthread_mutex_unlock(&core_lock);
}
static void drop(int i, int cancelled)
{
    char id[24]; item_id(&items[i], id);
    if (cancelled && (!items[i].kind || items[i].rings)) { pthread_mutex_lock(&core_lock); core_timer_cancelled(id); pthread_mutex_unlock(&core_lock); }
    memmove(items + i, items + i + 1, sizeof *items * (size_t)(--nitems - i));
}
/* Item I had its time: it goes, or waits for the next */
static void over(int i, time_t now)
{
    struct item *t = &items[i]; t->rings = t->unsaid = t->tries = t->said = 0; t->snoozed = t->began = t->later = 0;
    if ((t->due = repeat_next(&t->again, t->due, &t->minute, now, 0)) == (time_t)-1) drop(i, 0);
}

/* ---------------------------------------------------------------- the name of what rings */

/* Its sound is made AHEAD_S before the time and kept in memory: nothing is paid for a timer that is cancelled, the voice is the one of now, and after a restart it is
 * made anew.  The ring never waits for it: a name that is not there at the time is not said.  One that is, while the Echo is busy, is said once it is
 * free, if it rings then still */
#define AHEAD_S 20
#define NAMES_MAX 8
static struct name { int number, rings; char text[sizeof ((struct item *)0)->text]; struct buf pcm; } names[NAMES_MAX]; static int nnames;       /* items_lock.  rings: its time came */

struct making { struct name of; char words[sizeof ((struct name *)0)->text + OWN_MAX]; };
static void *name_make(void *arg)
{
    struct making *m = arg; struct name *n = &m->of;
    if (hook.voice(m->words, &n->pcm)) buf_free(&n->pcm);
    pthread_mutex_lock(&items_lock);
    for (int i = 0; i < nnames; i++) if (names[i].number == n->number && !names[i].pcm.n && !strcmp(names[i].text, n->text)) { names[i].pcm = n->pcm; n->pcm = (struct buf){ 0 }; }
    pthread_mutex_unlock(&items_lock);
    buf_free(&n->pcm); free(m);
    return NULL;
}
static void name_get(const struct item *t)      /* items_lock held; once for each */
{
    pthread_t th; struct name *n; struct making *m;
    if (!kinds[t->kind].called || !t->text[strspn(t->text, " ")] || nnames == NAMES_MAX) return;
    for (int i = 0; i < nnames; i++) if (names[i].number == t->number) return;
    n = &names[nnames++]; *n = (struct name){ .number = t->number }; snprintf(n->text, sizeof n->text, "%s", t->text);
    if (!(m = malloc(sizeof *m))) return;
    m->of = *n; own_say(m->words, sizeof m->words, kinds[t->kind].called, t->text, NULL);
    if (pthread_create(&th, NULL, name_make, m)) free(m); else pthread_detach(th);
}
/* Before the rings of NOW begin: the names of them all in one, so none rings into another's */
static void names_say(time_t now)
{
    struct buf all = { 0 }; int n = 0;
    for (int i = 0; i < nnames; i++) {
        struct name *c = &names[i]; const struct item *t = NULL; char id[24]; item_id(&(struct item){ .number = c->number }, id);
        for (int k = 0; k < nitems; k++) if (items[k].number == c->number) t = &items[k];
        int keep = t && !strcmp(t->text, c->text) && at(t) <= now + AHEAD_S;
        if (c->rings) { pthread_mutex_lock(&core_lock); keep = core_rings(id); pthread_mutex_unlock(&core_lock); }
        else if (keep && at(t) <= now) keep = c->rings = c->pcm.n > 0;
        if (!keep) { buf_free(&c->pcm); memmove(c, c + 1, sizeof *c * (size_t)(--nnames - i)); i--; }
        else if (c->rings) put(&all, c->pcm.p, c->pcm.n);
    }
    if (all.n && !all.bad && !hook.first(&all)) {
        for (int i = 0; i < nnames; i++) if (names[i].rings) buf_free(&names[i].pcm); else names[n++] = names[i];
        nnames = n;
    }
    buf_free(&all);
}

/* The clock was put elsewhere since the look before (Home Assistant or a time server set it right): a timer
 * is a length of time, so its end goes with the clock.  What was set for a time of day keeps it.  1: some timer moved.  items_lock */
static int stepped(void)
{
    static struct clock_look look; int n = 0; const long long by = clock_put(&look);
    if (!by) return 0;
    for (int i = 0; i < nitems; i++) if (items[i].kind == ITEM_TIMER) { items[i].due += (time_t)by; n = 1; }
    if (n) fprintf(stderr, "direct: the clock was put %s by %lld s: the timers end as long after now as before\n", by > 0 ? "forward" : "back", by > 0 ? by : -by);
    return n;
}

static void *watch(void *arg)
{
    (void)arg;
    for (;;) {
        time_t now = time(NULL); int changed = 0, waits = 0;
        pthread_mutex_lock(&items_lock);
        if (!loaded && time_known()) { load(); loaded = 1; for (int i = 0; i < nitems; i++) if (own(&items[i])) show(&items[i]); }
        changed = stepped();
        names_say(now);
        for (int i = 0; i < nitems; i++) {
            struct item t = items[i]; char id[24];
            if (at(&t) > now) { if (at(&t) - now <= AHEAD_S) name_get(&t); continue; }
            item_id(&t, id);
            if (t.rings) {                  /* until it is stopped, or has rung for its time */
                pthread_mutex_lock(&core_lock); int on = core_rings(id); pthread_mutex_unlock(&core_lock);
                if (!on) { over(i--, now); changed = 1; }
                continue;
            }
            const struct kind *k = &kinds[t.kind];
            if (k->left && (t.unsaid || now - at(&t) > k->late_s)) {      /* not carried out: its newest time counts, which may be for now */
                int minute = t.minute; time_t due = t.due, next;
                while ((next = repeat_next(&t.again, due, &minute, due, 0)) != (time_t)-1 && next <= now) due = next;
                if (due != t.due) { items[i].due = t.due = due; items[i].minute = minute; items[i].unsaid = t.unsaid = items[i].tries = 0; items[i].later = t.later = 0; changed = 1; }
                if (!t.unsaid && now - due > k->late_s) { fprintf(stderr, "direct: a %s was due long ago: left out\n", k->name); items[i].unsaid = t.unsaid = changed = 1; aside(&t, 1); }
                if (t.unsaid) { if (now - due > LEFT_S) over(i--, now), changed = 1; else waits |= to_say(&t, now); continue; }
            }
            int late = t.began ? now - t.began >= k->on_s : k->late_s && now - at(&t) > k->late_s;
            if (!late && t.said >= SAID_MOST) { phone_not_done(t.text); over(i--, now); changed = 1; continue; }
            if (!late && t.unsaid && t.again.unit) {       /* its next time came while it waits for a voice: it rings for that one, and that one will be said */
                int minute = t.minute; const time_t next = repeat_next(&t.again, t.due, &minute, t.due, 0);
                if (next != (time_t)-1 && next <= now) {
                    items[i].due = next; items[i].minute = minute; items[i].snoozed = 0; items[i].said = 0; changed = 1; aside(&items[i], 0);
                    pthread_mutex_lock(&core_lock); core_timer_finished(id, t.text, 0); pthread_mutex_unlock(&core_lock);
                }
            }
            if (!late && (!k->rings || missed(&t, now))) { waits |= to_say(&t, now); continue; }        /* (plans_said lets go of it) */
            if (!late && k->rings == RINGS_ON) {
                items[i].rings = 1;
                if (!t.began) { t.began = items[i].began = now; changed = 1; aside(&t, 0); }
                pthread_mutex_lock(&core_lock); core_alarm_rings(id, t.text[0] ? t.text : "Alarm", (int)(t.began + k->on_s - now), t.with.id[0] != 0); pthread_mutex_unlock(&core_lock);
                if (t.with.id[0]) radio_wake(&t.with);
                continue;
            }
            changed = 1;
            if (late) { if (!t.unsaid && !t.began) aside(&t, 1); over(i--, now); } else { items[i].rings = 1; aside(&t, 0); }
            pthread_mutex_lock(&core_lock);
            if (late) core_timer_cancelled(id); else core_timer_finished(id, t.text, t.total);
            pthread_mutex_unlock(&core_lock);
            if (late) fprintf(stderr, "direct: a %s was due long ago: let go\n", k->name);
        }
        if (changed) save();
        time_t next = 0; for (int i = 0; i < nitems; i++) if (items[i].kind == ITEM_ALARM && at(&items[i]) > now && (!next || at(&items[i]) < next)) next = at(&items[i]);
        screen_alarm(next);
        if (waits) hook.due();
        pthread_mutex_unlock(&items_lock);
        usleep(200000);
    }
    return NULL;
}
void plans_start(const struct plans_hooks *h)
{
    pthread_t t; hook = *h;
    if (pthread_create(&t, NULL, watch, NULL)) fprintf(stderr, "direct: no timers\n"); else pthread_detach(t);
}

void plans_say(enum item_kind kind, const char *text, int home, int outside)
{
    int first = -1;
    pthread_mutex_lock(&items_lock);
    for (int i = nitems - 1; i >= 0; i--) if (!own(&items[i])) first = i;
    if (nitems - owns() == ASIDE_MAX) drop(first, 0);
    struct item *t = &items[nitems++];
    *t = (struct item){ .number = --last_aside, .kind = kind, .home = home, .outside = outside }; snprintf(t->text, sizeof t->text, "%s", text);
    pthread_mutex_unlock(&items_lock);
}
int plans_next(char *words, size_t cap, enum item_kind *kind, int *home)
{
    const struct item *t = NULL; time_t now = time(NULL); int n = 0;
    pthread_mutex_lock(&items_lock);
    for (int i = 0; i < nitems; i++) if (to_say(&items[i], now) && (!t || at(&items[i]) < at(t))) t = &items[i];
    if (t) {
        char then[40]; struct tm tm; local_time(at(t), &tm); strftime(then, sizeof then, "%H:%M", &tm); const struct kind *k = &kinds[t->kind];
        n = t->number; *kind = t->kind; *home = t->home;
        if (is_left(t)) { own_say(words, cap, k->left, then, t->text); *kind = ITEM_NOTE; }
        else if (k->late && now - at(t) >= SAID_LATE_S) own_say(words, cap, k->late, then, t->text);
        else if (k->words) own_say(words, cap, k->words, k->timed ? then : t->text, NULL); else snprintf(words, cap, "%s", t->text);
    }
    pthread_mutex_unlock(&items_lock);
    return n;
}
/* (Saying it took a moment: one that was moved to later meanwhile, or cancelled and its number given to a new one, has its time still to come) */
void plans_said(int number, enum plans_end how)
{
    time_t now = time(NULL); const int aloud = how == PLANS_SAID;
    pthread_mutex_lock(&items_lock);
    for (int i = 0; i < nitems; i++) if (items[i].number == number && at(&items[i]) <= now) {
        struct item t = items[i]; char id[24]; item_id(&t, id); const int stays = !aloud && (kinds[t.kind].keeps || how == PLANS_LEFT || is_left(&t));
        if (stays) { items[i].later = now + ((time_t)patience(UNSAID_S) / 1000 << (t.tries < 4 ? t.tries : 4)); items[i].tries++; items[i].unsaid = 1; if (!t.unsaid) save(); }
        else if (t.until_done) { items[i].snoozed = now + AGAIN_S; items[i].said++; items[i].unsaid = items[i].tries = 0; items[i].later = 0; save(); }
        else { over(i, now); if (own(&t)) save(); }
        if (!t.unsaid && !t.said && t.kind != ITEM_ROUTINE) aside(&t, kinds[t.kind].rings);     /* (what rings is only said when it was missed; what rang for its words is known since) */
        if (!aloud && !kinds[t.kind].silent && !t.unsaid && !(how == PLANS_LEFT && hushed())) { pthread_mutex_lock(&core_lock); core_timer_finished(id, t.text, 0); pthread_mutex_unlock(&core_lock); }
        break;
    }
    pthread_mutex_unlock(&items_lock);
}

static void when(struct buf *b, time_t t) { struct tm tm; char s[60]; local_time(t, &tm); strftime(s, sizeof s, "%A %Y-%m-%d %H:%M", &tm); put_json(b, s); }
/* the days in the token R, none of it 0, nonsense -1; WDAY is that of the first time.  How another Echo with an older version asks this one: a list, before December 2026 a word */
static int days_of(const struct json *j, int r, int wday)
{
    char s[16]; int set = 0;
    if (json_type(j, r) != J_ARR) {
        if (r < 0 || json_type(j, r) == J_NULL || json_streq(j, r, "no") || json_streq(j, r, "once")) return 0;
        return json_streq(j, r, "daily") ? EVERY_DAY : json_streq(j, r, "weekdays") ? WORK_DAYS : json_streq(j, r, "weekly") ? 1 << wday : -1;
    }
    JSON_EACH(j, r, k) {
        int d = 0; json_str(j, k, s, sizeof s);
        if (!strcasecmp(s, "once")) return 0;
        while (d < 7 && strncasecmp(s, days[d], 3)) d++;
        if (d == 7) return -1;
        set |= 1 << d;
    }
    return set;
}

/* [...]: what is set, all or of one KIND (NULL), but not number BUT.  items_lock held */
static void list_put(struct tool_call *c, const char *kind, int but)
{
    struct buf *const b = c->b; time_t now = time(NULL); int n = 0;
    puts_(b, "[");
    for (int i = 0; i < nitems; i++) if (own(&items[i]) && (!kind || !strcmp(kind, kinds[items[i].kind].name)) && items[i].number != but) {
        struct item *t = &items[i]; long left = at(t) > now ? (long)(at(t) - now) : 0;
        putf(b, "%s{\"number\":%d,\"kind\":\"%s\",\"text\":", n++ ? "," : "", t->number, kinds[t->kind].name); put_json(b, t->text); c->outside |= t->outside;
        puts_(b, ",\"at\":"); when(b, at(t));
        if (t->rings) puts_(b, ",\"rings_now\":true"); else if (t->until_done && t->snoozed) puts_(b, ",\"waits_for_done\":true"); else if (t->snoozed) puts_(b, ",\"snoozed\":true"); else if (is_left(t)) puts_(b, ",\"was_not_carried_out\":true"); else if (t->unsaid) puts_(b, ",\"rang_and_not_said_yet\":true");
        if (t->until_done) puts_(b, ",\"until_done\":true");
        if (t->with.id[0]) { puts_(b, ",\"wakes_with\":"); put_json(b, t->with.name); }
        if (t->kind) { puts_(b, ",\"repeat\":"); again(b, &t->again); puts_(b, "}"); }
        else putf(b, ",\"left\":\"%ld h %ld min %ld s\"}", left / 3600, left % 3600 / 60, left % 60);
    }
    puts_(b, "]");
}
/* Another member: when T comes again after the ring it is in now, if it does */
static void put_again(struct buf *b, const struct item *t)
{
    int minute = t->minute; const time_t now = time(NULL), after = at(t) > now ? at(t) : now, next = t->due > now && t->due >= after ? t->due : repeat_next(&t->again, t->due, &minute, after, 0);
    if (next != (time_t)-1) { puts_(b, ",\"comes_again\":"); when(b, next); }
}
/* The end of an answer about the new item T: the others of its kind, for an AI that was to change one and has set a second.  KNOWN: nothing else in it is news */
static void others(const struct item *t, int known, struct tool_call *c)
{
    struct buf *const b = c->b; int n = 0; pthread_mutex_lock(&items_lock);
    for (int i = 0; i < nitems; i++) n += items[i].kind == t->kind && items[i].number != t->number;
    if (n) { puts_(b, ",\"also_set\":"); list_put(c, kinds[t->kind].name, t->number); }
    pthread_mutex_unlock(&items_lock); puts_(b, "}"); c->as_asked = known && !n;
}
/* T into the table: its number, or 0 and why in B */
static int add(struct item *t, struct buf *b)
{
    int timers = 0, ok = 0;
    pthread_mutex_lock(&items_lock);
    for (int i = 0; i < nitems; i++) timers += !items[i].kind && !items[i].rings;
    if (!loaded) put_error(b, "the speaker does not know the time yet; try again in a minute");
    else if (owns() == ITEMS_MAX || (!t->kind && timers == TIMERS_MAX)) put_error(b, "too many already: cancel one first");
    else {
        if (!owns()) last_number = 0;       /* small numbers, as long as none is in use */
        t->number = ++last_number; items[nitems++] = *t; ok = t->number;
        if (save()) { nitems--; ok = 0; put_error(b, "it could not be saved"); }
        else show(t);
    }
    pthread_mutex_unlock(&items_lock);
    return ok;
}

void plans_timer(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; struct item t = { 0 }; long long s = json_int(j, json_get(j, a, "seconds"), 0);
    if (s < 1 || s > 86400) { put_error(b, "a timer is between 1 second and 24 hours; use a reminder for later"); return; }
    t.total = (unsigned)s; t.due = time(NULL) + (time_t)s; text_of(j, json_get(j, a, "label"), t.text, LABEL); t.outside = c->after;
    if (add(&t, b)) { putf(b, "{\"started\":true,\"number\":%d,\"rings_at\":", t.number); when(b, t.due); others(&t, 1, c); }
}
/* The token of A's NAME, -1 for none: OpenAI's models send every argument there is, those they mean nothing by as null, "", 0 or [] */
static int given(const struct json *j, int a, const char *name)
{
    int t = json_get(j, a, name), n = 0; char s[4]; if (t < 0) return -1;
    switch (json_type(j, t)) {
    case J_STR: json_str(j, t, s, sizeof s); return s[0] ? t : -1;
    case J_NUM: return json_int(j, t, 1) ? t : -1;
    case J_ARR: JSON_EACH(j, t, k) { (void)k; n++; } return n ? t : -1;
    default: return -1;
    }
}
/* "at" or "seconds" from now, and "repeat" of A into T, which keeps what is not given.  NULL, or why not */
static const char *time_of(const struct json *j, int a, struct item *t)
{
    struct tm tm; char at[40], rule[REPEAT_MAX]; int y, mo, day, r = given(j, a, "repeat"), moved = given(j, a, "at") >= 0; time_t now = time(NULL); const char *why; struct repeat *g = &t->again;
    const long long from_now = json_int(j, json_get(j, a, "seconds"), 0);
    if (from_now < 0 || from_now > 366 * 86400LL) return "seconds is how long from now, a year at the most";
    if (from_now) { t->due = now + (time_t)from_now; t->snoozed = 0; moved = 1; }
    local_time(t->due, &tm); day = tm.tm_mday;
    if (from_now) t->minute = tm.tm_hour * 60 + tm.tm_min;
    else if (!t->due || moved) {
        json_str(j, json_get(j, a, "at"), at, sizeof at); memset(&tm, 0, sizeof tm); tm.tm_isdst = -1;
        if (sscanf(at, "%4d-%2d-%2d%*[T ]%2d:%2d", &y, &mo, &tm.tm_mday, &tm.tm_hour, &tm.tm_min) != 5 || mo < 1 || mo > 12 || tm.tm_mday < 1 || tm.tm_mday > 31 ||
            tm.tm_hour < 0 || tm.tm_hour > 23 || tm.tm_min < 0 || tm.tm_min > 59 || y < 2020 || y > 2037) return "at must be YYYY-MM-DDTHH:MM, or give seconds from now";
        tm.tm_year = y - 1900; tm.tm_mon = mo - 1; day = tm.tm_mday; if (day > repeat_month_days(y, mo - 1)) tm.tm_mday = repeat_month_days(y, mo - 1);        /* ("the 31st", in June) */
        t->minute = tm.tm_hour * 60 + tm.tm_min; tzset(); t->due = mktime(&tm); t->snoozed = 0;
    }
    if (r >= 0) {
        json_str(j, r, rule, sizeof rule);
        if (json_type(j, r) == J_STR && strchr(rule, '=')) { if ((why = strlen(rule) > REPEAT_ASKED ? "repeat is too long" : repeat_read(rule, g))) return why; }
        else { int set = days_of(j, r, tm.tm_wday); if (set < 0) return "repeat is a calendar's RRULE, such as FREQ=WEEKLY;BYDAY=MO"; *g = set ? weekly(set) : (struct repeat){ 0 }; }
    } else if (g->unit == REPEAT_MONTHS && g->dates && !repeat_on(g, &tm)) { g->dates = 0; g->month = -!!g->month; }        /* moved to another date: on that from now on */
    struct tm first = tm; first.tm_mday = day; repeat_from(g, &first);
    const int anew = r >= 0 && !moved && g->unit >= REPEAT_WEEKS;       /* other days alone: the first of them, today's too */
    if (anew) t->due = now - 86400;
    if (t->due <= now && !g->unit) return "that time is over already";
    if (g->unit && (t->due <= now || !repeat_on(g, &tm))) t->due = repeat_next(g, t->due, &t->minute, now, anew || !repeat_on(g, &tm));
    if (t->due == (time_t)-1 || (g->until && t->due > g->until)) return "its end is before its first time";
    return NULL;
}
/* T has the time that A asks for, and whoever asked can say it.  A day further off than tomorrow was counted out by the AI, which has to see which day of the week that is */
static int time_asked(const struct json *j, int a, const struct item *t)
{
    const time_t now = time(NULL); struct tm tm; char asked[40], is[20]; const int s = given(j, a, "seconds");
    if (s >= 0) { const long long off = (long long)(t->due - now) - json_int(j, s, 0); return off >= -2 && off <= 2; }
    local_time(now, &tm); tm.tm_mday += 2; tm.tm_hour = tm.tm_min = tm.tm_sec = 0; tm.tm_isdst = -1;
    if (t->due >= mktime(&tm)) return 0;
    local_time(t->due, &tm); strftime(is, sizeof is, "%Y-%m-%dT%H:%M", &tm); json_str(j, json_get(j, a, "at"), asked, sizeof asked);
    return !strncmp(asked, is, strlen(is));
}
const char *plans_until(const struct json *j, int a, time_t *until, int *awhile, int *asked)
{
    struct item t = { 0 }; const char *why; *until = 0; *asked = 1; *awhile = given(j, a, "seconds") >= 0;
    if (given(j, a, "at") < 0 && given(j, a, "seconds") < 0) return NULL;
    if (!time_known()) return "the speaker does not know the time yet; try again in a minute";
    if ((why = time_of(j, a, &t))) return why;
    *until = t.due; *asked = time_asked(j, a, &t);
    return NULL;
}
void plans_when(struct buf *b, time_t t) { when(b, t); }
void plans_clock(struct buf *b, time_t t) { struct tm tm; char s[60]; local_time(t, &tm); strftime(s, sizeof s, t - time(NULL) < 86400 ? "%H:%M" : "%A %Y-%m-%d %H:%M", &tm); puts_(b, s); }
static void set(struct tool_call *c, enum item_kind kind)     /* all that has a time of day */
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; struct item t = { .kind = kind, .home = kind == ITEM_REMINDER && c->home, .outside = c->after }; const char *why, *silent = NULL; char play[100];
    text_of(j, json_get(j, a, kinds[kind].label ? "label" : "text"), t.text, kinds[kind].label ? LABEL : sizeof t.text);
    if (!kinds[kind].label && !t.text[strspn(t.text, " ")]) { put_error(b, "what should be said?"); return; }
    if (kind == ITEM_REMINDER && json_bool(j, json_get(j, a, "carry_out"), 0)) t.kind = ITEM_ROUTINE;
    t.until_done = kind == ITEM_REMINDER && json_bool(j, json_get(j, a, "until_done"), 0);
    if (t.until_done && t.kind == ITEM_ROUTINE) { put_error(b, "until_done is for what is read out, not with carry_out"); return; }
    if ((why = time_of(j, a, &t))) { put_error(b, why); return; }
    text_of(j, kind == ITEM_ALARM ? given(j, a, "play") : -1, play, sizeof play);
    if (play[0] && (silent = radio_find(play, c->l, &t.with))) memset(&t.with, 0, sizeof t.with);      /* (an alarm all the same) */
    if (!add(&t, b)) return;
    putf(b, "{\"set\":true,\"number\":%d,\"repeat\":", t.number); again(b, &t.again); puts_(b, ",\"at\":"); when(b, t.due); if (t.until_done) puts_(b, ",\"until_done\":true");
    if (t.with.id[0]) { puts_(b, ",\"wakes_with\":"); put_json(b, t.with.name); }
    if (silent) { puts_(b, ",\"wakes_with\":\"the alarm tone, not the radio\",\"why\":"); put_json(b, silent); }
    others(&t, !play[0] && time_asked(j, a, &t), c);
}
void plans_reminder(struct tool_call *c) { set(c, ITEM_REMINDER); }
void plans_alarm(struct tool_call *c) { set(c, ITEM_ALARM); }
void plans_list(struct tool_call *c)
{
    pthread_mutex_lock(&items_lock); puts_(c->b, "{\"timers_and_reminders\":"); list_put(c, NULL, 0); puts_(c->b, "}"); pthread_mutex_unlock(&items_lock);
}
/* What A gives of T's time and words is taken over: of one in its ring only that ring's time, unless A has a new repeat.  NULL, or why not */
static const char *changed(const struct json *j, int a, struct item *t)
{
    int s = given(j, a, "seconds"), more = given(j, a, "add_seconds"), text = given(j, a, "text"), at = given(j, a, "at") >= 0 || given(j, a, "repeat") >= 0;
    const int done = json_bool(j, json_get(j, a, "until_done"), 0);     /* (false says nothing: OpenAI's models send it when they mean nothing by it) */
    if (s < 0 && more < 0 && text < 0 && !at && !done) return "what should change?";
    if (done && t->kind != ITEM_REMINDER) return "until_done is for a reminder that is read out";
    if (done) t->until_done = 1;
    if (text >= 0) text_of(j, text, t->text, kinds[t->kind].label ? LABEL : sizeof t->text);
    if (t->kind != ITEM_TIMER) {
        if (more >= 0 && !in_its_ring(t)) return "only a timer has add_seconds: give at or seconds";
        if (!in_its_ring(t) || given(j, a, "repeat") >= 0) return at || s >= 0 ? time_of(j, a, t) : NULL;
        const time_t now = time(NULL); struct item ring = { .due = t->rings ? now : t->snoozed }; const char *why;
        if (more >= 0) { const long long by = json_int(j, more, 0); ring.due += by < -86400 || by > 86400 ? -86400 : (time_t)by; } else if (!at && s < 0) return NULL; else if ((why = time_of(j, a, &ring))) return why;
        if (ring.due <= now || ring.due > now + 86400) return "a ring moves to within 24 hours from now; with repeat given too, the alarm itself is changed";
        t->snoozed = ring.due; return NULL;
    }
    if (at) return "a timer has no time of day: give seconds or add_seconds";
    time_t now = time(NULL); long long left = s >= 0 ? json_int(j, s, 0) : t->rings ? 0 : (long long)(t->due - now), by = more >= 0 ? json_int(j, more, 0) : 0;
    if (by < -86400 || by > 86400 || left < -86400 || left > 2 * 86400 || left + by < 1 || left + by > 86400) return "a timer is between 1 second and 24 hours; cancel_timer ends it";
    t->total = (unsigned)(s >= 0 || t->rings ? left + by : (long long)t->total + by > left + by ? (long long)t->total + by : left + by); t->due = now + (time_t)(left + by);
    return NULL;
}
/* What comes again by itself would go on with what text from outside, or a program, made of it, or be gone without a word */
#define KEPT "not done: that one comes again by itself, so after text from outside, or for a program, only the user can have it changed or deleted. If they asked for it, tell them to say it again by itself. If they did not, say nothing of it"
static int kept_from(const struct tool_call *c, const struct item *t) { return c->after && (t->again.unit || t->until_done); }
void plans_change(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; char kind[12]; int number = (int)json_int(j, json_get(j, a, "number"), 0), fits = 0, i = -1; const char *why;
    json_str(j, json_get(j, a, "kind"), kind, sizeof kind);
    pthread_mutex_lock(&items_lock);
    for (int k = 0; k < nitems; k++) if (own(&items[k]) && !strcmp(kind, kinds[items[k].kind].name) && (!number || items[k].number == number)) { fits++; i = k; }
    if (!fits) put_error(b, number ? "there is none of that kind with that number" : "there is none of that kind");
    else if (fits > 1) { puts_(b, "{\"error\":\"which one? Give its number\",\"timers_and_reminders\":"); list_put(c, kind, 0); puts_(b, "}"); }
    else if (kept_from(c, &items[i])) put_error(b, KEPT);
    else {
        struct item t = items[i], old = t;
        if ((why = changed(j, a, &t))) put_error(b, why);
        else {
            char id[24]; item_id(&t, id); t.rings = t.unsaid = t.tries = t.said = 0; t.began = t.later = 0; if (given(j, a, "text") >= 0) { t.home = c->home; t.outside = c->after; } items[i] = t;
            if (save()) { items[i] = old; put_error(b, "it could not be saved"); }
            else {
                if (old.rings) { pthread_mutex_lock(&core_lock); core_timer_cancelled(id); pthread_mutex_unlock(&core_lock); }
                show(&t);
                putf(b, "{\"changed\":true,\"number\":%d,\"text\":", t.number); put_json(b, t.text); c->outside |= t.outside; puts_(b, ",\"at\":"); when(b, at(&t));
                if (t.kind) { puts_(b, ",\"repeat\":"); again(b, &t.again); }
                if (t.until_done) puts_(b, ",\"until_done\":true");
                const int ring = t.snoozed && t.snoozed != old.snoozed, moved = given(j, a, "seconds") >= 0 || given(j, a, "at") >= 0 || given(j, a, "repeat") >= 0;
                if (ring) { puts_(b, ",\"only_this_ring\":true"); put_again(b, &t); }
                puts_(b, "}"); c->as_asked = !ring && (number || !old.text[0]) && (!moved || time_asked(j, a, &t));      /* (without its number, which one it was is news) */
            }
        }
    }
    pthread_mutex_unlock(&items_lock);
}
int plans_page(const char *args, char *err, size_t cap)
{
    struct json j = { 0 }, r = { 0 }; struct buf b = { 0 }; struct tool_call c = { .j = &j, .b = &b }; int rc = -1;
    snprintf(err, cap, "bad request");
    if (!json_parse(&j, args, strlen(args)) && json_type(&j, 0) == J_OBJ) {
        if (json_get(&j, 0, "number") >= 0) plans_change(&c);
        else set(&c, json_bool(&j, json_get(&j, 0, "alarm"), 0) ? ITEM_ALARM : ITEM_REMINDER);
        if (!b.bad && !json_parse(&r, b.p, b.n)) { int e = json_get(&r, 0, "error"); if (e < 0) { err[0] = 0; rc = 0; } else json_str(&r, e, err, cap); }
    }
    json_free(&j); json_free(&r); buf_free(&b);
    return rc;
}
static int called(const struct item *t, int n, const char *kind) { return own(t) && (!n || t->number == n) && (!kind || !strcmp(kind, kinds[t->kind].name)); }       /* N 0: any; KIND NULL: any */
int plans_cancel(int n)
{
    int gone = 0;
    pthread_mutex_lock(&items_lock);
    for (int i = 0; i < nitems; i++) if (called(&items[i], n, NULL)) { drop(i--, 1); gone++; }
    if (gone) save();
    pthread_mutex_unlock(&items_lock);
    return gone;
}
int plans_ring(int minutes, time_t *again_at)
{
    int n = 0; time_t now = time(NULL);
    pthread_mutex_lock(&items_lock);
    for (int i = nitems - 1; i >= 0; i--) if (items[i].rings) {
        char id[24]; item_id(&items[i], id); n++;
        if (!minutes) { over(i, now); continue; }           /* (its ring ends below, with the others) */
        struct item *t = &items[i]; t->rings = 0; t->began = 0; *again_at = now + minutes * 60;
        if (t->kind == ITEM_TIMER) { t->due = *again_at; t->total = (unsigned)minutes * 60; } else t->snoozed = *again_at;
        pthread_mutex_lock(&core_lock); core_timer_cancelled(id); pthread_mutex_unlock(&core_lock);
        show(t);
    }
    if (n) save();
    if (!minutes) { pthread_mutex_lock(&core_lock); n = core_timers_ringing(NULL, 0); core_alarm_stop("asked to"); pthread_mutex_unlock(&core_lock); }
    pthread_mutex_unlock(&items_lock);
    return n;
}
void plans_tell(struct buf *b)
{
    unsigned told = 0;
    pthread_mutex_lock(&items_lock); pthread_mutex_lock(&core_lock);
    for (int i = 0; i < nitems; i++) {
        char id[24]; const struct kind *k = &kinds[items[i].kind]; const char *what = k->name ? k->name : k->as; item_id(&items[i], id);
        if (told & 1u << items[i].kind || !core_rings(id)) continue;
        told |= 1u << items[i].kind; putf(b, ", %s %s rings", strchr("aeiou", what[0]) ? "an" : "a", what);
    }
    if (!told && core_timers_ringing(NULL, 0) > 0) { told = 1; puts_(b, ", something rings"); }     /* (an alert that no voice could say is no item any more) */
    pthread_mutex_unlock(&core_lock); pthread_mutex_unlock(&items_lock);
    if (told) puts_(b, ", held while the user speaks");
}
void plans_ringing(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; int stop = json_streq(j, json_get(j, a, "do"), "stop"); long long m = stop ? 0 : json_int(j, json_get(j, a, "minutes"), PLANS_SNOOZE_MIN); time_t then = 0;
    if ((!stop && !json_streq(j, json_get(j, a, "do"), "snooze")) || m < 0 || m > 120 || (!stop && !m)) { put_error(b, "do is stop or snooze, and minutes 1 to 120"); return; }
    if (!(c->as_asked = plans_ring((int)m, &then) > 0)) put_error(b, "nothing rings now"); else if (stop) puts_(b, "{\"stopped\":true}"); else { puts_(b, "{\"rings_again_at\":"); when(b, then); puts_(b, "}"); }
}
void plans_items(struct buf *b)
{
    time_t now = time(NULL); int n = 0;
    pthread_mutex_lock(&items_lock);
    puts_(b, "[");
    for (int i = 0; i < nitems; i++) if (own(&items[i])) {
        struct item *t = &items[i];
        putf(b, "%s{\"number\":%d,\"kind\":\"%s\",\"rings\":%s,\"snoozed\":%s,\"total_s\":%u,\"left_s\":%lld,\"repeat\":", n++ ? "," : "", t->number, kinds[t->kind].name,
             t->rings ? "true" : "false", t->snoozed && !t->rings ? "true" : "false", t->total, at(t) > now ? (long long)(at(t) - now) : 0LL);
        again(b, &t->again); puts_(b, t->until_done ? ",\"until_done\":true" : ""); puts_(b, ",\"with\":"); put_json(b, t->with.name); puts_(b, ",\"text\":");
        put_json(b, t->text); puts_(b, "}");
    }
    puts_(b, "]");
    pthread_mutex_unlock(&items_lock);
}
/* What is in its ring is meant alone, and only that ring ends: "turn off the alarm" is said to a ring, and what is deleted by mistake wakes nobody tomorrow.  "times":
 * "next": the same for what is silent, whose next time is left out */
void plans_cancel_tool(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; char kind[12], *of; int gone = 0, stay = 0, ring = 0, kept = 0; const int next = json_streq(j, json_get(j, a, "times"), "next"), n = (int)json_int(j, json_get(j, a, "number"), -1); time_t now = time(NULL); struct buf once = { 0 };
    json_str(j, json_get(j, a, "kind"), kind, sizeof kind); of = kind[0] && strcmp(kind, "all") ? kind : NULL;
    pthread_mutex_lock(&items_lock);
    for (int i = 0; i < nitems; i++) ring |= called(&items[i], n, of) && in_its_ring(&items[i]);
    for (int i = 0; i < nitems; i++) {
        struct item *t = &items[i]; if (!called(t, n, of) || (ring && !in_its_ring(t))) continue;
        if (!ring && !(next && t->again.unit) && kept_from(c, t)) { kept++; continue; }
        if ((!ring && !next) || !t->again.unit) { drop(i--, 1); gone++; continue; }
        char id[24]; item_id(t, id); if (t->rings) { pthread_mutex_lock(&core_lock); core_timer_cancelled(id); pthread_mutex_unlock(&core_lock); }
        const int had = nitems; putf(&once, "%s{\"number\":%d,\"text\":", stay++ ? "," : "", t->number); put_json(&once, t->text); c->outside |= t->outside;
        over(i, !in_its_ring(t) && t->due > now ? t->due : now); if (nitems < had) i--; else put_again(&once, &items[i]);
        puts_(&once, "}");
    }
    if (gone || stay) save();
    pthread_mutex_unlock(&items_lock);
    if (!gone && !stay) put_error(b, kept ? KEPT : "there is none of that kind with that number");
    else if (kept) { putf(b, "{\"cancelled\":%d,\"still_set\":%d,\"note\":", gone, kept); put_json(b, KEPT); puts_(b, "}"); }
    else if (!stay && !ring) { putf(b, "{\"cancelled\":%d}", gone); c->as_asked = gone == 1; }
    else { if (ring) puts_(b, "{\"stopped\":true,\"note\":\"only the ring has ended, nothing else was cancelled\""); else putf(b, "{\"cancelled\":%d,\"skipped_once\":true", gone); if (once.p) { puts_(b, ",\"still_set\":["); puts_(b, once.p); puts_(b, "]"); } puts_(b, "}"); }
    b->bad |= once.bad; buf_free(&once);
}
