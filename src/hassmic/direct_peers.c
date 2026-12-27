/* What the Echos of one network ask each other in direct mode: which room one is in, what it remembers, to say something aloud, to use a tool
 * there (a timer, the volume, the radio), and to take over the AIs and all else on the AI page.
 *
 * An Echo asks another straight at its settings page's port, POST /api/direct-peer, so it knows whether it was heard; its address
 * comes from the signed beacons (arb.c).  Request and answer are JSON, sealed with a key that only the Echos of the network can
 * derive (arb_derive): "<nonce><mac><text>" in hex digits.  An answer is bound to its request's nonce.  A request says whom it is
 * for and when it was made, and one that has something done is taken once: a recording of it is worth nothing to anybody.
 *
 *   {"to": node, "at": unix time, "speaks": PEERS_SPEAK, "do": "room"} -> {"room": the note on its settings page, "" for none, "speaks", and shared_sum() of each thing they share}
 *   {... "do": "notes", "notes": shared_give() of some}       -> {"notes": shared_give() of all}; the same with "lists"; without what is gone to one that does not speak 2
 *   {... "do": "say", "from": room or "", "text": ...}        -> {"said": true} or {"no": why not}
 *   {... "do": "tool", "name": ..., "args": {...}}            -> {"told": what the tool told, as JSON} or {"no": why not}; "home": true where an AI at home asks, as in a turn that was said to one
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
#include "direct_talk.h"
#include "direct_trust.h"
#include "direct_tools.h"
#include "direct_wire.h"
#include "json.h"
#include "web.h"
#include "ws.h"
#include "../third_party/monocypher.h"

#define FRESH_MS 60000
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

static const char OLDER[] = "its software is older and cannot do this yet";
static int speaks(void) { const char *t = getenv("HASSMIC_PEER_SPEAKS"); return t ? atoi(t) : PEERS_SPEAK; }      /* (tests: 0, as an Echo of before December 26, 2026, which says nothing of it) */
static void put_speaks(struct buf *b) { if (speaks()) putf(b, "\"speaks\":%d,", speaks()); }
static int its_speaks(const struct json *j) { return (int)json_int(j, json_get(j, 0, "speaks"), 0); }
/* Asks NODE to do ASK (the JSON's members after "at"), for at most MS.  The text of its answer in J, to be freed with it; NULL: none, WHY in a few words */
static char *ask(const char *node, const struct buf *ask, int ms, const struct limit *l, struct json *j, const char **why)
{
    uint8_t key[32], id[8], nonce[NONCE], back[NONCE]; unsigned ip; char at[80], where[INET_ADDRSTRLEN], *text = NULL; int port = core_web_port;
    struct buf q = { 0 }, body = { 0 }, out = { 0 }; struct fault f; const char *t = getenv("HASSMIC_PEER_PORTS"), *p;     /* (tests: "node=port ...", all on one address) */
    *why = "it is not there now";
    if (arb_member(node, id, &ip) || arb_derive(LABEL, key)) return NULL;
    if (t && (p = strstr(t, node)) && p[strlen(node)] == '=') port = atoi(p + strlen(node) + 1);
    inet_ntop(AF_INET, &(struct in_addr){ ip }, where, sizeof where); snprintf(at, sizeof at, "http://%s:%d", where, port);
    puts_(&q, "{\"to\":"); put_json(&q, node); putf(&q, ",\"at\":%lld,", (long long)time(NULL)); put_speaks(&q); put(&q, ask->p, ask->n); puts_(&q, "}"); q.bad |= ask->bad;
    seal(&body, key, NULL, &q, nonce); if (q.p) crypto_wipe(q.p, q.n);
    if (body.n > WEB_PEER_MAX) *why = "it is too much to send";
    else if (!wire_post(&(struct post){ .base = at, .path = "/api/direct-peer", .auth = "", .key = "", .headers = (const char *const[]){ "Content-Type: text/plain", NULL }, .connect_s = 2,
                                   .total_s = limit_s(limit_end(l, ms)), .stop = l ? l->stop : NULL }, &body, &out, &f)) {
        *why = "it gave no answer that makes sense";
        if (out.p && !out.bad && (text = opened(out.p, key, nonce, back)) && json_parse(j, text, strlen(text))) { free(text); text = NULL; }
    } else if (f.status == 404) *why = OLDER;
    else if (f.status == 403) *why = "it did not take the request; the clock of one of the two may be wrong";
    crypto_wipe(key, sizeof key); buf_free(&q); buf_free(&body); buf_free(&out);
    return text;
}

/* ---------------------------------------------------------------- their rooms */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
/* What all of them have the same.  One that an older Echo does not know stays here */
static struct shared *const same[] = { &shared_notes, &shared_lists };
#define SAME (sizeof same / sizeof *same)
struct sums { char of[SAME][SHARED_SUM]; };
static struct sums sums_now(void) { struct sums s; memset(&s, 0, sizeof s); for (size_t i = 0; i < SAME; i++) shared_sum(same[i], s.of[i]); return s; }

static struct peer { char node[64], room[96]; } rooms[PEERS]; static int nrooms, reading; static long long read_at; static struct sums had;      /* had: ours when they were compared, "" not with all of them */

static int members(struct peer *p)          /* those of the network heard from lately, without rooms */
{
    char m[2048]; struct json j = { 0 }; int n = 0;
    arb_members_json(m, sizeof m);
    if (!json_parse(&j, m, strlen(m))) JSON_EACH(&j, 0, k) if (n < PEERS && json_str(&j, json_get(&j, k, "node"), p[n].node, sizeof p[n].node)) p[n++].room[0] = 0;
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
            if (text) json_str(&j, json_get(&j, 0, "room"), p[i].room, sizeof p[i].room);
            now = sums_now(); all &= text != NULL;
            for (size_t k = 0; text && k < SAME; k++) if (json_str(&j, json_get(&j, 0, same[k]->sum), its, sizeof its) && its[0] && strcmp(its, now.of[k])) share(same[k], p[i].node, its_speaks(&j) >= 2);
            json_free(&j); free(text);
        }
        now = sums_now();
    } while (memcmp(&sum, &now, sizeof sum) && ++round < 4);
    buf_free(&q);
    pthread_mutex_lock(&lock);
    memcpy(rooms, p, sizeof rooms); nrooms = n; reading = 0; read_at = limit_now(); if (all) had = sum; else memset(&had, 0, sizeof had);
    pthread_mutex_unlock(&lock);
    return NULL;
}
void peers_fresh(int asked)
{
    struct peer p[PEERS]; pthread_t t; int n = members(p), fresh; struct sums sum = sums_now();
    pthread_mutex_lock(&lock);
    fresh = had.of[0][0] != 0;
    if (n && !reading && (n != nrooms || (fresh && memcmp(&sum, &had, sizeof sum)) || ((asked || !fresh) && limit_now() - read_at > FRESH_MS)) && !pthread_create(&t, NULL, read_rooms, NULL)) { pthread_detach(t); reading = 1; }
    pthread_mutex_unlock(&lock);
}
/* The others there are now, each with what it is called in ROOM: its room, where it has one that no other has, else its node */
static int named(struct peer *p)
{
    int n = members(p);
    pthread_mutex_lock(&lock);
    for (int i = 0; i < n; i++) {
        const char *room = ""; int same = 0;
        for (int k = 0; k < nrooms; k++) if (!strcmp(rooms[k].node, p[i].node)) room = rooms[k].room;
        for (int k = 0; k < nrooms; k++) same += !strcasecmp(rooms[k].room, room);
        snprintf(p[i].room, sizeof p[i].room, "%s", room[0] && same == 1 ? room : p[i].node);
    }
    pthread_mutex_unlock(&lock);
    return n;
}
int peers_names(struct buf *b)
{
    struct peer p[PEERS]; int n = named(p);
    for (int i = 0; i < n; i++) { if (i) puts_(b, ","); put_json(b, p[i].room); }
    return n;
}
void peers_node(const char *name, char node[64])
{
    struct peer p[PEERS]; int n = named(p);
    snprintf(node, 64, "%s", name);
    for (int i = 0; i < n; i++) if (!strcasecmp(p[i].room, name)) { memcpy(node, p[i].node, 64); return; }
}

/* ---------------------------------------------------------------- something done there */

struct telling { struct peer to; const struct buf *q; const struct limit *l; pthread_t t; int on; char no[200]; };     /* no: "" it is done */
static void *tell_one(void *arg)
{
    struct telling *s = arg; const char *why; struct json j = { 0 }; char *text = ask(s->to.node, s->q, ASK_MS, s->l, &j, &why);
    if (!text) snprintf(s->no, sizeof s->no, "%s", why);
    else json_str(&j, json_get(&j, 0, "no"), s->no, sizeof s->no);
    json_free(&j); free(text);
    return NULL;
}
/* The Echo NAME, NULL: all others at the same time, asked for Q.  Into B, as JSON: where that is DONE and where not */
static void tell(const char *name, const struct buf *q, const struct limit *l, const char *done, struct buf *b)
{
    struct telling s[PEERS]; struct peer p[PEERS]; char node[64] = ""; int n = named(p), k = 0;
    if (name) peers_node(name, node);
    for (int i = 0; i < n; i++) if (!name || !strcmp(p[i].node, node)) {
        s[k] = (struct telling){ .to = p[i], .q = q, .l = l }; s[k].on = !pthread_create(&s[k].t, NULL, tell_one, &s[k]);
        if (!s[k].on) tell_one(&s[k]);
        k++;
    }
    for (int i = 0; i < k; i++) if (s[i].on) pthread_join(s[i].t, NULL);
    for (int no = 0; no < 2; no++) {
        int c = 0; putf(b, no ? ",\"not_%s\":[" : "{\"%s\":[", done);
        for (int i = 0; i < k; i++) if (!s[i].no[0] == !no) {
            if (c++) puts_(b, ",");
            if (no) puts_(b, "{\"echo\":");
            put_json(b, s[i].to.room);
            if (no) { puts_(b, ",\"why\":"); put_json(b, s[i].no); puts_(b, "}"); }
        }
        puts_(b, "]");
    }
    if (!k) puts_(b, ",\"error\":\"there is no such Echo now\"");
    puts_(b, "}");
}
void peers_say(const char *name, const char *text, const struct limit *l, struct buf *b)
{
    char room[96]; struct buf q = { 0 }; web_note(room, sizeof room);
    puts_(&q, "\"do\":\"say\",\"from\":"); put_json(&q, room); puts_(&q, ",\"text\":"); put_json(&q, text);
    tell(name, &q, l, "said_at", b); buf_free(&q);
}
void peers_tool_all(const char *tool, const struct json *j, int args, int home, const struct limit *l, struct buf *b)
{
    struct peer p[PEERS]; int n = named(p);
    for (int i = 0; i < n; i++) { puts_(b, ","); put_json(b, p[i].room); puts_(b, ":"); peers_tool(p[i].room, tool, j, args, 0, home, l, b); }
}
void peers_tool(const char *name, const char *tool, const struct json *j, int args, int needs, int home, const struct limit *l, struct buf *b)
{
    char node[64], no[200], *text = NULL; const char *why = NULL; struct json r = { 0 }; struct buf q = { 0 }; peers_node(name, node);
    if (needs) { puts_(&q, "\"do\":\"room\""); if ((text = ask(node, &q, ASK_MS, l, &r, &why))) why = its_speaks(&r) < needs ? OLDER : NULL; json_free(&r); r = (struct json){ 0 }; free(text); text = NULL; q.n = 0; }
    puts_(&q, "\"do\":\"tool\",\"name\":"); put_json(&q, tool); puts_(&q, ",\"args\":"); wire_raw(&q, j, args); if (home) puts_(&q, ",\"home\":true"); if (talk_outside()) puts_(&q, ",\"outside\":true");
    if (!why) text = ask(node, &q, TOOL_MS, l, &r, &why);
    int told = text ? json_get(&r, 0, "told") : -1;
    if (told >= 0) { wire_raw(b, &r, told); talk_told(json_bool(&r, json_get(&r, 0, "outside"), 0)); }
    else {
        if (text && json_str(&r, json_get(&r, 0, "no"), no, sizeof no)) why = no;
        puts_(b, "{\"error\":"); put_json(b, why); puts_(b, "}");
    }
    json_free(&r); free(text); buf_free(&q);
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
__attribute__((constructor)) static void began_now(void) { began_ms = limit_now(); }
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
    if (!json_str(j, json_get(j, 0, "text"), text, sizeof text) || !text[0]) return tools_aloud("");
    json_str(j, json_get(j, 0, "from"), from, sizeof from);
    return tools_aloud(from[0] ? own_say(all, sizeof all, OWN_FROM_ROOM, from, text) : own_say(all, sizeof all, OWN_FROM_HOME, text, NULL));
}
static const char *tool_here(const struct json *j, struct buf *b)      /* NULL, or why not */
{
    struct limit l = { NULL, limit_now() + TOOL_MS - 1000 }; struct buf told = { 0 }; char name[40]; const char *no = NULL;
    json_str(j, json_get(j, 0, "name"), name, sizeof name);
    if (!direct_running()) return "it answers through Home Assistant";
    const int outside = tools_run_asked(name, j, json_get(j, 0, "args"), json_bool(j, json_get(j, 0, "home"), 0), json_bool(j, json_get(j, 0, "outside"), 0), &l, &told);
    if (outside < 0) no = OLDER;
    else { puts_(b, "{\"told\":"); puts_(b, told.p ? told.p : "{}"); puts_(b, outside ? ",\"outside\":true}" : "}"); b->bad |= told.bad; }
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
    if (!strcmp(what, "room")) { struct sums now = sums_now(); web_note(room, sizeof room); puts_(&a, "{"); put_speaks(&a); puts_(&a, "\"room\":"); put_json(&a, room); for (size_t i = 0; i < SAME; i++) putf(&a, ",\"%s\":\"%s\"", same[i]->sum, now.of[i]); puts_(&a, "}"); }
    else if (s) { shared_take(s, &j, json_get(&j, 0, s->name)); putf(&a, "{\"%s\":", s->name); shared_give(s, &a, NULL, -1, its_speaks(&j) >= 2, 0); puts_(&a, "}"); }     /* (twice does no harm) */
    else if (!first_time(nonce, at, now)) goto out;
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
