/* What the Echos of one network ask each other in direct mode: which room one is in, what it remembers, to say something aloud, to use a tool
 * there (a timer, the volume, the radio), and to take over the AIs and all else on the AI page.
 *
 * An Echo asks another straight at its settings page's port, POST /api/direct-peer, so it knows whether it was heard; its address
 * comes from the signed beacons (arb.c).  Request and answer are JSON, sealed with a key that only the Echos of the network can
 * derive (arb_derive): "<nonce><mac><text>" in hex digits.  An answer is bound to its request's nonce.  A request says whom it is
 * for and when it was made, and one that has something done is taken once: a recording of it is worth nothing to anybody.
 * What was taken is forgotten with a restart, and the clock is only as true as the time server.  So such a request also names
 * the run of the asked one that it is meant for, a random number of its process: another run does nothing and tells its own,
 * {"anew": run}, and is asked once more.  "room" tells it as well, so that this is seldom needed.
 *
 *   {"to": node, "at": unix time, "speaks": PEERS_SPEAK, "run": its run or "", "do": "room"} -> {"room": the note on its settings page, "" for none, "speaks", "run", and shared_sum() of each thing they share}
 *   {... "do": "timers"}                                     -> {"timers": plans_items()}, for the settings page
 *   {... "do": "notes", "notes": shared_give() of some}       -> {"notes": shared_give() of all}; the same with "lists"; without what is gone to one that does not speak 2
 *   {... "do": "say", "from": room or "", "text": ...}        -> {"said": true} or {"no": why not}; "home" and "outside" as with "tool"
 *   {... "do": "tool", "name": ..., "args": {...}}            -> {"told": what the tool told, as JSON, "as_asked": as direct_call.h has it, "outside"} or {"no": why not}; "home": true where an AI at home asks, as in a turn that was said to one
 *   {... "do": "turn", "q": ..., "did": [...], "a": ...}     -> {"known": true}: a question whose wake word both heard and the asking one answered
 *   {... "do": "take", "settings": direct.json, keys and all, "calendars": calendars_give(), "phone": phone_give(), "certs": certs_give()} -> {"taken": true} or {"no": why not} */
#include "direct_peers.h"
#include "direct_own.h"
#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "arb.h"
#include "core.h"
#include "direct.h"
#include "direct_calendar.h"
#include "direct_lists.h"
#include "direct_notes.h"
#include "direct_phone.h"
#include "direct_plans.h"
#include "direct_talk.h"
#include "direct_trust.h"
#include "direct_tools.h"
#include "direct_wire.h"
#include "json.h"
#include "web.h"
#include "ws.h"
#include "../third_party/monocypher.h"

#define FRESH_MS 60000
#define KNOWN_MS (24 * 3600 * 1000LL)        /* one that is gone is still named so long: a timer there runs no longer than that */
#define ASK_MS 4000
#define TOOL_MS 12000                       /* (finding a radio station takes a while) */
#define SKEW_S 90                           /* how far two clocks may be apart */
#define LABEL "hassmic direct peers 1"
enum { NONCE = 24, MAC = 16, HEAD = NONCE + MAC };

/* ---------------------------------------------------------------- sealed */

/* AD: what it answers; NULL for a request */
static void seal(struct buf *out, const uint8_t key[32], const uint8_t *ad, const struct buf *text, uint8_t nonce[NONCE])
{
    uint8_t *d = text->bad || !text->p ? NULL : malloc(HEAD + text->n); char h[3];
    if (!d) { out->bad = 1; return; }
    ws_random(nonce, NONCE); memcpy(d, nonce, NONCE);
    crypto_aead_lock(d + HEAD, d + NONCE, key, nonce, ad, ad ? NONCE : 0, (const uint8_t *)text->p, text->n);
    for (size_t i = 0; i < HEAD + text->n; i++) { snprintf(h, sizeof h, "%02x", d[i]); puts_(out, h); }
    free(d);
}
/* the text, to be freed, and its NONCE; NULL: not sealed with KEY for AD */
static char *opened(const char *s, const uint8_t key[32], const uint8_t *ad, uint8_t nonce[NONCE])
{
    size_t n = strlen(s) / 2; unsigned v; uint8_t *d; char *text;
    if (n <= HEAD || strspn(s, "0123456789abcdef") != 2 * n || s[2 * n] || !(d = malloc(n))) return NULL;
    for (size_t i = 0; i < n; i++) { sscanf(s + 2 * i, "%2x", &v); d[i] = (uint8_t)v; }
    memcpy(nonce, d, NONCE);
    if ((text = calloc(1, n - HEAD + 1)) && crypto_aead_unlock((uint8_t *)text, d + NONCE, key, nonce, ad, ad ? NONCE : 0, d + HEAD, n - HEAD)) { free(text); text = NULL; }
    free(d);
    return text;
}

/* ---------------------------------------------------------------- asking another */

static const char ODD[] = "it gave no answer that makes sense", OLDER[] = "its software is older and cannot do this yet";
static int speaks(void) { const char *t = getenv("HASSMIC_PEER_SPEAKS"); return t ? atoi(t) : PEERS_SPEAK; }      /* (tests: 0, as an Echo of before December 26, 2026, which says nothing of it) */
static void put_speaks(struct buf *b) { if (speaks()) putf(b, "\"speaks\":%d,", speaks()); }
static int its_speaks(const struct json *j) { return (int)json_int(j, json_get(j, 0, "speaks"), 0); }
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
enum { RUN = 16 + 1 };
static char our_run[RUN]; static struct { char node[64], run[RUN]; } runs[PEERS]; static int next_run;       /* lock, but ours: each one's run as it was told last */
static void run_of(const char *node, char run[RUN])
{
    run[0] = 0; pthread_mutex_lock(&lock);
    for (int i = 0; i < PEERS; i++) if (!strcmp(runs[i].node, node)) memcpy(run, runs[i].run, RUN);
    pthread_mutex_unlock(&lock);
}
static void run_told(const char *node, const struct json *j, int t)
{
    char run[RUN]; int i = 0; if (!json_str(j, t, run, sizeof run)) return;
    pthread_mutex_lock(&lock);
    while (i < PEERS && strcmp(runs[i].node, node)) i++;
    if (i == PEERS) { i = next_run++ % PEERS; snprintf(runs[i].node, sizeof runs[i].node, "%s", node); }
    memcpy(runs[i].run, run, RUN); pthread_mutex_unlock(&lock);
}
/* Asks NODE to do ASK (the JSON's members after "at"), for at most MS.  The text of its answer in J, to be freed with it; NULL: none, WHY in a few words */
static char *ask_once(const char *node, const struct buf *ask, int ms, const struct limit *l, struct json *j, const char **why)
{
    uint8_t key[32], id[8], nonce[NONCE], back[NONCE]; unsigned ip; char run[RUN], at[80], where[INET_ADDRSTRLEN], *text = NULL; int port = core_web_port;
    struct buf q = { 0 }, body = { 0 }, out = { 0 }; struct fault f; const char *t = getenv("HASSMIC_PEER_PORTS"), *p;     /* (tests: "node=port ...", all on one address) */
    *why = "it does not answer now";
    if (arb_member(node, id, &ip) || arb_derive(LABEL, key)) return NULL;
    if (t && (p = strstr(t, node)) && p[strlen(node)] == '=') port = atoi(p + strlen(node) + 1);
    inet_ntop(AF_INET, &(struct in_addr){ ip }, where, sizeof where); snprintf(at, sizeof at, "http://%s:%d", where, port);
    puts_(&q, "{\"to\":"); put_json(&q, node); putf(&q, ",\"at\":%lld,", (long long)time(NULL)); put_speaks(&q); run_of(node, run); if (speaks()) { puts_(&q, "\"run\":"); put_json(&q, run); puts_(&q, ","); } put(&q, ask->p, ask->n); puts_(&q, "}"); q.bad |= ask->bad;
    seal(&body, key, NULL, &q, nonce); if (q.p) crypto_wipe(q.p, q.n);
    if (body.n > WEB_PEER_MAX) *why = "it is too much to send";
    else if (!wire_post(&(struct post){ .base = at, .path = "/api/direct-peer", .auth = "", .key = "", .headers = (const char *const[]){ "Content-Type: text/plain", NULL }, .connect_s = 2,
                                   .total_s = limit_s(limit_end(l, ms)), .stop = l ? l->stop : NULL }, &body, &out, &f)) {
        *why = ODD;
        if (out.p && !out.bad && (text = opened(out.p, key, nonce, back)) && json_parse(j, text, strlen(text))) { free(text); text = NULL; }
    } else if (f.status == 404) *why = OLDER;
    else if (f.status == 403) *why = "it did not take the request; the clock of one of the two may be wrong";
    crypto_wipe(key, sizeof key); buf_free(&q); buf_free(&body); buf_free(&out);
    return text;
}
static char *ask(const char *node, const struct buf *ask, int ms, const struct limit *l, struct json *j, const char **why)
{
    char *text = NULL; int anew = 1;
    for (int i = 0; i < 2 && anew >= 0; i++) {
        json_free(j); free(text); *j = (struct json){ 0 }; anew = -1;
        if ((text = ask_once(node, ask, ms, l, j, why)) && (anew = json_get(j, 0, "anew")) >= 0) run_told(node, j, anew);
    }
    if (anew >= 0) { free(text); text = NULL; *why = ODD; }
    return text;
}

/* ---------------------------------------------------------------- their rooms */

/* What all of them have the same.  One that an older Echo does not know stays here */
static struct shared *const same[] = { &shared_notes, &shared_lists };
#define SAME (sizeof same / sizeof *same)
struct sums { char of[SAME][SHARED_SUM]; };
static struct sums sums_now(void) { struct sums s; memset(&s, 0, sizeof s); for (size_t i = 0; i < SAME; i++) shared_sum(same[i], s.of[i]); return s; }

/* rooms: the NROOMS that were there when they were read last, and behind them those that went before, up to NKNOWN, with when they were there last */
static struct peer { char node[64], room[96]; long long seen; } rooms[PEERS]; static int nrooms, nknown, reading; static long long read_at; static struct sums had;      /* had: ours when they were compared, "" not with all of them */
static int among(const struct peer *p, int n, const char *node) { for (int i = 0; i < n; i++) if (!strcmp(p[i].node, node)) return 1; return 0; }

static int members(struct peer *p)          /* those of the network heard from lately, without rooms */
{
    char m[2048]; struct json j = { 0 }; int n = 0;
    arb_members_json(m, sizeof m);
    if (!json_parse(&j, m, strlen(m))) JSON_EACH(&j, 0, k) if (n < PEERS && json_str(&j, json_get(&j, k, "node"), p[n].node, sizeof p[n].node)) { p[n].room[0] = 0; p[n++].seen = limit_now(); }
    json_free(&j);
    return n;
}
/* S becomes the same at NODE and here: first what it has, then those of ours that it lacks, in as many requests as it takes.  GONE: also what is gone */
static void share(struct shared *s, const char *node, int gone)
{
    struct buf q = { 0 }; int more = 1; char *before = NULL, open[60]; snprintf(open, sizeof open, "\"do\":\"%s\",\"%s\":", s->name, s->name); puts_(&q, open); puts_(&q, "[]");
    for (int k = 0; more && k < 20; k++) {
        struct json j = { 0 }; const char *why; char *text = ask(node, &q, ASK_MS, NULL, &j, &why); int theirs = text ? json_get(&j, 0, s->name) : -1;
        more = 0;
        if (text && before && !strcmp(text, before)) theirs = -1;       /* it took nothing of the last ones, so it would not of the next */
        if (theirs >= 0) { shared_take(s, &j, theirs); q.n = 0; puts_(&q, open); more = shared_give(s, &q, &j, theirs, gone, WEB_BODY_MAX / 3); }
        json_free(&j); free(before); before = text;
    }
    free(before); buf_free(&q);
}
static void *read_rooms(void *arg)
{
    struct peer p[PEERS]; int n, round = 0, all; struct buf q = { 0 }; const char *why; struct sums sum, now; char its[SHARED_SUM]; (void)arg;
    puts_(&q, "\"do\":\"room\"");
    do {                                    /* once more when something changed meanwhile: what the last one told is news to the first */
        n = members(p); sum = sums_now(); all = 1;
        for (int i = 0; i < n; i++) {
            struct json j = { 0 }; char *text = ask(p[i].node, &q, ASK_MS, NULL, &j, &why);
            if (text) { json_str(&j, json_get(&j, 0, "room"), p[i].room, sizeof p[i].room); run_told(p[i].node, &j, json_get(&j, 0, "run")); }
            else { pthread_mutex_lock(&lock); for (int k = 0; k < nknown; k++) if (!strcmp(rooms[k].node, p[i].node)) memcpy(p[i].room, rooms[k].room, sizeof p[i].room); pthread_mutex_unlock(&lock); }       /* (as it was called) */
            now = sums_now(); all &= text != NULL;
            for (size_t k = 0; text && k < SAME; k++) if (json_str(&j, json_get(&j, 0, same[k]->sum), its, sizeof its) && its[0] && strcmp(its, now.of[k])) share(same[k], p[i].node, its_speaks(&j) >= 2);
            json_free(&j); free(text);
        }
        now = sums_now();
    } while (memcmp(&sum, &now, sizeof sum) && ++round < 4);
    buf_free(&q);
    pthread_mutex_lock(&lock);
    nrooms = n;
    for (int i = 0; i < nknown && n < PEERS; i++) if (!among(p, n, rooms[i].node) && limit_now() - rooms[i].seen < KNOWN_MS) p[n++] = rooms[i];
    memcpy(rooms, p, sizeof *p * (size_t)n); nknown = n; reading = 0; read_at = limit_now(); if (all) had = sum; else memset(&had, 0, sizeof had);
    pthread_mutex_unlock(&lock);
    return NULL;
}
void peers_fresh(int asked)
{
    struct peer p[PEERS]; pthread_t t; int n = members(p), fresh; struct sums sum = sums_now();
    pthread_mutex_lock(&lock);
    fresh = had.of[0][0] != 0;
    for (int k = 0; k < nknown; k++) if (among(p, n, rooms[k].node)) rooms[k].seen = limit_now();
    if (n && !reading && (n != nrooms || (fresh && memcmp(&sum, &had, sizeof sum)) || ((asked || !fresh) && limit_now() - read_at > FRESH_MS)) && !pthread_create(&t, NULL, read_rooms, NULL)) { pthread_detach(t); reading = 1; }
    pthread_mutex_unlock(&lock);
}
/* The others there are now, each with what it is called in ROOM: its room, where it has one that no other has, else its node.  GONE: behind them those that were
 * there within a day, too; none of them takes the name of one that is there */
static int named(struct peer *p, int gone)
{
    const int there = members(p); int n = there;
    pthread_mutex_lock(&lock);
    for (int k = 0; gone && k < nknown && n < PEERS; k++) if (!among(p, n, rooms[k].node) && limit_now() - rooms[k].seen < KNOWN_MS) p[n++] = rooms[k];
    for (int i = 0; i < n; i++) {
        const char *room = ""; int same = 0;
        for (int k = 0; k < nknown; k++) if (!strcmp(rooms[k].node, p[i].node)) room = rooms[k].room;
        for (int k = 0; k < nknown; k++) same += among(p, i < there ? there : n, rooms[k].node) && !strcasecmp(rooms[k].room, room);
        snprintf(p[i].room, sizeof p[i].room, "%s", room[0] && same == 1 ? room : p[i].node);
    }
    pthread_mutex_unlock(&lock);
    return n;
}
int peers_names(struct buf *b)
{
    struct peer p[PEERS]; int n = named(p, 0);
    for (int i = 0; i < n; i++) { if (i) puts_(b, ","); put_json(b, p[i].room); }
    return n;
}
void peers_node(const char *name, char node[64])
{
    struct peer p[PEERS]; int n = named(p, 0);
    snprintf(node, 64, "%s", name);
    for (int i = 0; i < n; i++) if (!strcasecmp(p[i].room, name)) { memcpy(node, p[i].node, 64); return; }
}

/* ---------------------------------------------------------------- something done there */

/* One Echo's answer.  no: why there is none, or why what was asked was not done, "" it was */
struct answer { struct peer from; const struct buf *q; const struct limit *l; pthread_t t; int on; char *text, no[200]; struct json j; };
static void *ask_one(void *arg)
{
    struct answer *s = arg; const char *why; s->text = ask(s->from.node, s->q, ASK_MS, s->l, &s->j, &why);
    if (!s->text) snprintf(s->no, sizeof s->no, "%s", why); else json_str(&s->j, json_get(&s->j, 0, "no"), s->no, sizeof s->no);
    return NULL;
}
/* The N of S asked for Q, all at the same time: it takes as long as the slowest of them, ASK_MS at most.  Then answers_free */
static void ask_all(struct answer *s, int n, const struct buf *q, const struct limit *l)
{
    for (int i = 0; i < n; i++) { s[i].q = q; s[i].l = l; s[i].on = !pthread_create(&s[i].t, NULL, ask_one, &s[i]); if (!s[i].on) ask_one(&s[i]); }
    for (int i = 0; i < n; i++) if (s[i].on) pthread_join(s[i].t, NULL);
}
static void answers_free(struct answer *s, int n) { for (int i = 0; i < n; i++) { json_free(&s[i].j); free(s[i].text); } }
/* The Echo NAME, NULL: all others at the same time, asked for Q.  Into B, as JSON: where that is DONE and where not.  1: at all of them */
static int tell(const char *name, const struct buf *q, const struct limit *l, const char *done, struct buf *b)
{
    struct answer s[PEERS]; struct peer p[PEERS]; char node[64] = ""; int n = named(p, 0), k = 0, missed = 0;
    if (name) peers_node(name, node);
    for (int i = 0; i < n; i++) if (!name || !strcmp(p[i].node, node)) s[k++] = (struct answer){ .from = p[i] };
    ask_all(s, k, q, l);
    for (int no = 0; no < 2; no++) {
        int c = 0; putf(b, no ? ",\"not_%s\":[" : "{\"%s\":[", done);
        for (int i = 0; i < k; i++) if (!s[i].no[0] == !no) {
            if (c++) puts_(b, ",");
            if (no) puts_(b, "{\"echo\":");
            put_json(b, s[i].from.room);
            if (no) { puts_(b, ",\"why\":"); put_json(b, s[i].no); puts_(b, "}"); }
        }
        puts_(b, "]");
    }
    if (!k) puts_(b, ",\"error\":\"there is no such Echo now\"");
    puts_(b, "}");
    for (int i = 0; i < k; i++) if (s[i].no[0]) missed = 1;
    answers_free(s, k);
    return k && !missed;
}
static void put_from(struct buf *q, const struct tool_call *c) { if (c->home) puts_(q, ",\"home\":true"); if (talk_outside()) puts_(q, ",\"outside\":true"); }      /* whose words they are: direct_talk.h */
void peers_say(const char *name, const char *text, struct tool_call *c)
{
    char room[96]; struct buf q = { 0 }; web_note(room, sizeof room);
    puts_(&q, "\"do\":\"say\",\"from\":"); put_json(&q, room); puts_(&q, ",\"text\":"); put_json(&q, text); put_from(&q, c);
    c->as_asked = tell(name, &q, c->l, "said_at", c->b);
    buf_free(&q);
}
static void put_tool(struct buf *q, const char *tool, const struct tool_call *c)
{
    puts_(q, "\"do\":\"tool\",\"name\":"); put_json(q, tool); puts_(q, ",\"args\":"); wire_raw(q, c->j, c->a); put_from(q, c);
}
/* What a tool told there, in the answer R, into C's B; none: WHY */
static void put_told(struct tool_call *c, const struct json *r, int told, const char *why)
{
    if (told >= 0) { wire_raw(c->b, r, told); talk_told(json_bool(r, json_get(r, 0, "outside"), 0)); }
    else put_error(c->b, why);
}
void peers_tool_all(const char *tool, struct tool_call *c)
{
    struct answer s[PEERS]; struct peer p[PEERS]; struct buf q = { 0 }; int n = named(p, 1);
    put_tool(&q, tool, c);
    for (int i = 0; i < n; i++) s[i] = (struct answer){ .from = p[i] };
    ask_all(s, n, &q, c->l);
    for (int i = 0; i < n; i++) { puts_(c->b, ","); put_json(c->b, p[i].room); puts_(c->b, ":"); put_told(c, &s[i].j, s[i].text ? json_get(&s[i].j, 0, "told") : -1, s[i].no[0] ? s[i].no : ODD); }
    answers_free(s, n); buf_free(&q);
}
void peers_tool(const char *name, const char *tool, int needs, struct tool_call *c)
{
    char node[64], no[200], *text = NULL; const char *why = NULL; struct json r = { 0 }; struct buf q = { 0 }; peers_node(name, node);
    if (needs) { puts_(&q, "\"do\":\"room\""); if ((text = ask(node, &q, ASK_MS, c->l, &r, &why))) why = its_speaks(&r) < needs ? OLDER : NULL; json_free(&r); r = (struct json){ 0 }; free(text); text = NULL; q.n = 0; }
    put_tool(&q, tool, c);
    if (!why && (text = ask(node, &q, TOOL_MS, c->l, &r, &why)) && json_str(&r, json_get(&r, 0, "no"), no, sizeof no)) why = no;
    c->as_asked = json_bool(&r, json_get(&r, 0, "as_asked"), 0);
    put_told(c, &r, text ? json_get(&r, 0, "told") : -1, why);
    json_free(&r); free(text); buf_free(&q);
}
int peers_known(void) { struct peer p[PEERS]; return named(p, 1); }
void peers_timers(struct buf *b)
{
    struct answer s[PEERS]; struct peer p[PEERS]; struct buf q = { 0 }; int n = named(p, 1);
    puts_(&q, "\"do\":\"timers\""); puts_(b, "[");
    for (int i = 0; i < n; i++) s[i] = (struct answer){ .from = p[i] };
    ask_all(s, n, &q, NULL);
    for (int i = 0; i < n; i++) {
        int t = s[i].text ? json_get(&s[i].j, 0, "timers") : -1;
        puts_(b, i ? ",{\"echo\":" : "{\"echo\":"); put_json(b, p[i].room);
        if (t >= 0) { puts_(b, ",\"timers\":"); wire_raw(b, &s[i].j, t); } else { puts_(b, ",\"why\":"); put_json(b, s[i].no[0] ? s[i].no : ODD); }
        puts_(b, "}");
    }
    puts_(b, "]"); answers_free(s, n); buf_free(&q);
}
struct turn { struct buf q; struct peers to; };
static void *give_turn(void *arg)
{
    struct turn *t = arg;
    for (int i = 0; i < t->to.n; i++) { struct json j = { 0 }; const char *why; free(ask(t->to.node[i], &t->q, ASK_MS, NULL, &j, &why)); json_free(&j); }
    buf_free(&t->q); free(t);
    return NULL;
}
void peers_heard(struct peers *near)
{
    struct peer p[PEERS]; int n = members(p); uint8_t id[8]; unsigned ip; near->n = 0;
    for (int i = 0; i < n; i++) if (!arb_member(p[i].node, id, &ip) && arb_round_claimed(id)) memcpy(near->node[near->n++], p[i].node, 64);
}
void peers_turn(const struct peers *near, const char *q, const char *did, const char *a, int home)
{
    struct turn *t = near->n ? calloc(1, sizeof *t) : NULL; pthread_t th;
    if (!t) return;
    t->to = *near;
    puts_(&t->q, "\"do\":\"turn\",\"q\":"); put_json(&t->q, q); puts_(&t->q, ",\"a\":"); put_json(&t->q, a); if (home) puts_(&t->q, ",\"home\":true");
    if (did && t->q.n + strlen(did) < WEB_BODY_MAX / 2 - 400) { puts_(&t->q, ",\"did\":["); puts_(&t->q, did); puts_(&t->q, "]"); }      /* (a long one stays here: the answer says what came of it) */
    if (pthread_create(&th, NULL, give_turn, t)) { buf_free(&t->q); free(t); } else pthread_detach(th);
}
void peers_give(const char *settings, struct buf *b)
{
    struct buf q = { 0 }; puts_(&q, "\"do\":\"take\",\"calendars\":"); calendars_give(&q); puts_(&q, ",\"phone\":"); phone_give(&q); puts_(&q, ",\"certs\":"); certs_give(&q); puts_(&q, ",\"settings\":"); puts_(&q, settings);
    tell(NULL, &q, NULL, "copied_to", b);
    if (q.p) crypto_wipe(q.p, q.n);
    buf_free(&q);
}

/* ---------------------------------------------------------------- being asked */

/* What is taken once only is taken if it was sent after FLOOR, by the sender's clock, and not taken yet.  FLOOR is when this
 * process began (what was sent before may have been taken by the one before, whose memory is gone) and then follows the
 * clock, SKEW_S behind.  It never goes back: a clock that is put back, by whoever answers for the time server too, makes
 * nothing fresh again.  The start is counted back from now, so a clock that was wrong when the Echo was switched on does not
 * matter once it is right.  What was taken is remembered until FLOOR has passed it: with a clock that was put back that is
 * longer, and with 32 remembered nothing more is taken */
static long long began_ms, floor_; static struct { uint8_t nonce[NONCE]; long long at; } taken[32];       /* lock */
__attribute__((constructor)) static void began_now(void) { uint8_t r[RUN / 2]; began_ms = limit_now(); ws_random(r, sizeof r); hex_of(our_run, r, sizeof r); }
static int first_time(const uint8_t nonce[NONCE], long long at, long long now)
{
    int free_ = -1, first = 1;
    long long start = now - (limit_now() - began_ms) / 1000;
    pthread_mutex_lock(&lock);
    if (floor_ < start) floor_ = start;
    if (floor_ < now - SKEW_S - 1) floor_ = now - SKEW_S - 1;
    for (int i = 0; i < 32; i++) if (taken[i].at <= floor_) free_ = i; else if (!memcmp(taken[i].nonce, nonce, NONCE)) first = 0;
    first &= at > floor_ && free_ >= 0;
    if (first) { memcpy(taken[free_].nonce, nonce, NONCE); taken[free_].at = at; }
    pthread_mutex_unlock(&lock);
    return first;
}
static const char *say_here(const struct json *j)      /* NULL, or why not */
{
    char text[PEERS_TEXT + 1], from[96], all[sizeof text + sizeof from + OWN_MAX];
    if (!direct_running()) return "it answers through Home Assistant, which makes its announcements";
    if (!json_str(j, json_get(j, 0, "text"), text, sizeof text) || !text[0]) return tools_aloud(ITEM_ANNOUNCED, "", 0);
    json_str(j, json_get(j, 0, "from"), from, sizeof from);
    int home = json_bool(j, json_get(j, 0, "home"), 0);
    talk_reads(json_bool(j, json_get(j, 0, "outside"), 0));
    const char *why = tools_aloud(ITEM_ANNOUNCED, from[0] ? own_say(all, sizeof all, OWN_FROM_ROOM, from, text) : own_say(all, sizeof all, OWN_FROM_HOME, text, NULL), home);
    talk_reads(0);
    return why;
}
static const char AT_HA[] = "it answers through Home Assistant";
static const char *tool_here(const struct json *j, struct buf *b)      /* NULL, or why not */
{
    struct limit l = { NULL, limit_now() + TOOL_MS - 1000 }; struct buf told = { 0 }; char name[40]; const char *no = NULL;
    struct tool_call c = { .j = j, .a = json_get(j, 0, "args"), .home = json_bool(j, json_get(j, 0, "home"), 0), .place = "", .l = &l, .b = &told };
    json_str(j, json_get(j, 0, "name"), name, sizeof name);
    if (!direct_running()) return AT_HA;
    const int outside = tools_run_asked(name, json_bool(j, json_get(j, 0, "outside"), 0), &c);
    if (outside < 0) no = OLDER;
    else { puts_(b, "{\"told\":"); puts_(b, told.p ? told.p : "{}"); puts_(b, c.as_asked ? ",\"as_asked\":true" : ""); puts_(b, outside ? ",\"outside\":true}" : "}"); b->bad |= told.bad; }
    buf_free(&told);
    return no;
}
static void turn_here(const struct json *j)
{
    char *q = wire_string(j, json_get(j, 0, "q")), *a = wire_string(j, json_get(j, 0, "a")); struct buf did = { 0 }; int d = json_get(j, 0, "did");
    if (d >= 0 && json_type(j, d) == J_ARR) { wire_raw(&did, j, d); if (did.p && did.n > 1) did.p[did.n - 1] = 0; }
    if (q && a && !did.bad) direct_turn(q, did.p ? did.p + 1 : NULL, a, json_bool(j, json_get(j, 0, "home"), 0));
    free(q); free(a); buf_free(&did);
}
static int take_here(const struct json *j, int (*keep)(const char *json, char *err, size_t cap), char *no, size_t cap)
{
    struct buf s = { 0 }; int k = json_get(j, 0, "settings"), rc;
    if (k >= 0) wire_raw(&s, j, k);
    certs_take(j, json_get(j, 0, "certs"));        /* (first: the services are tried as soon as they are there) */
    rc = keep(s.p && !s.bad ? s.p : "", no, cap);
    if (s.p) crypto_wipe(s.p, s.n);
    buf_free(&s);
    if (!rc) { calendars_take(j, json_get(j, 0, "calendars")); phone_take(j, json_get(j, 0, "phone")); }
    return rc;
}
int peers_answer(const char *body, struct buf *out, int (*keep)(const char *json, char *err, size_t cap))
{
    uint8_t key[32], nonce[NONCE], mine[NONCE]; struct json j = { 0 }; struct buf a = { 0 }; char what[16], to[64], room[96], why[200]; const char *no = NULL; struct shared *s = NULL; int rc = -1;
    if (arb_derive(LABEL, key)) return -1;
    char *text = opened(body, key, NULL, nonce);
    if (!text || json_parse(&j, text, strlen(text))) goto out;
    long long now = time(NULL), at = json_int(&j, json_get(&j, 0, "at"), 0);
    json_str(&j, json_get(&j, 0, "to"), to, sizeof to); json_str(&j, json_get(&j, 0, "do"), what, sizeof what);
    if (strcmp(to, core_node_name()) || at < now - SKEW_S || at > now + SKEW_S) goto out;
    for (size_t i = 0; i < SAME; i++) if (!strcmp(what, same[i]->name)) s = same[i];
    if (!strcmp(what, "room")) { struct sums now = sums_now(); web_note(room, sizeof room); puts_(&a, "{"); put_speaks(&a); putf(&a, "\"run\":\"%s\",", our_run); puts_(&a, "\"room\":"); put_json(&a, room); for (size_t i = 0; i < SAME; i++) putf(&a, ",\"%s\":\"%s\"", same[i]->sum, now.of[i]); puts_(&a, "}"); }
    else if (!strcmp(what, "timers")) { if (!direct_running()) no = AT_HA; else { puts_(&a, "{\"timers\":"); plans_items(&a); puts_(&a, "}"); } }      /* (as "room": asking twice does no harm, and a page asks often) */
    else if (s) { shared_take(s, &j, json_get(&j, 0, s->name)); putf(&a, "{\"%s\":", s->name); shared_give(s, &a, NULL, -1, its_speaks(&j) >= 2, 0); puts_(&a, "}"); }     /* (twice does no harm) */
    else if (!first_time(nonce, at, now)) goto out;
    else if (json_get(&j, 0, "run") >= 0 && !json_streq(&j, json_get(&j, 0, "run"), our_run)) putf(&a, "{\"anew\":\"%s\"}", our_run);      /* (one of an older version names none) */
    else if (!strcmp(what, "say")) { if (!(no = say_here(&j))) puts_(&a, "{\"said\":true}"); }
    else if (!strcmp(what, "tool")) no = tool_here(&j, &a);
    else if (!strcmp(what, "turn")) { turn_here(&j); puts_(&a, "{\"known\":true}"); }
    else if (!strcmp(what, "take")) { if (take_here(&j, keep, why, sizeof why)) no = why; else puts_(&a, "{\"taken\":true}"); }
    else no = OLDER;
    if (no) { puts_(&a, "{\"no\":"); put_json(&a, no); puts_(&a, "}"); }
    seal(out, key, nonce, &a, mine);
    rc = out->bad ? -1 : 0;
out:
    if (text) crypto_wipe(text, strlen(text));
    crypto_wipe(key, sizeof key); json_free(&j); free(text); buf_free(&a);
    return rc;
}
