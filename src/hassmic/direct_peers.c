/* What the Echos of one network ask each other in direct mode: which room one is in, and to say something aloud.
 *
 * An Echo asks another straight at its settings page's port, POST /api/direct-peer, so it knows whether it was heard; its address
 * comes from the signed beacons (arb.c).  Request and answer are JSON, sealed with a key that only the Echos of the network can
 * derive (arb_derive): "<nonce><mac><text>" in hex digits.  An answer is bound to its request's nonce.  A request says whom it is
 * for and when it was made, and one that has something done is taken once: a recording of it is worth nothing to anybody.
 *
 *   {"to": node, "at": unix time, "do": "room"}               -> {"room": the note on its settings page, "" for none}
 *   {... "do": "say", "from": room or "", "text": ...}        -> {"said": true} or {"no": why not} */
#include "direct_peers.h"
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
#include "direct_tools.h"
#include "direct_wire.h"
#include "json.h"
#include "web.h"
#include "ws.h"
#include "../third_party/monocypher.h"

#define PEERS 16
#define FRESH_MS 60000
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

/* Asks NODE to do ASK (the JSON's members after "at").  The text of its answer in J, to be freed with it; NULL: none, WHY in a few words */
static char *ask(const char *node, const struct buf *ask, const struct limit *l, struct json *j, const char **why)
{
    uint8_t key[32], id[8], nonce[NONCE], back[NONCE]; unsigned ip; char at[80], where[INET_ADDRSTRLEN], *text = NULL; int port = core_web_port;
    struct buf q = { 0 }, body = { 0 }, out = { 0 }; struct fault f; const char *t = getenv("HASSMIC_PEER_PORTS"), *p;     /* (tests: "node=port ...", all on one address) */
    *why = "it is not there now";
    if (arb_member(node, id, &ip) || arb_derive(LABEL, key)) return NULL;
    if (t && (p = strstr(t, node)) && p[strlen(node)] == '=') port = atoi(p + strlen(node) + 1);
    inet_ntop(AF_INET, &(struct in_addr){ ip }, where, sizeof where); snprintf(at, sizeof at, "http://%s:%d", where, port);
    puts_(&q, "{\"to\":"); put_json(&q, node); putf(&q, ",\"at\":%lld,", (long long)time(NULL)); put(&q, ask->p, ask->n); puts_(&q, "}"); q.bad |= ask->bad;
    seal(&body, key, NULL, &q, nonce);
    if (!wire_post(&(struct post){ .base = at, .path = "/api/direct-peer", .auth = "", .key = "", .headers = (const char *const[]){ "Content-Type: text/plain", NULL }, .connect_s = 2,
                                   .total_s = limit_s(limit_end(l, 4000)), .stop = l ? l->stop : NULL }, &body, &out, &f)) {
        *why = "it gave no answer that makes sense";
        if (out.p && !out.bad && (text = opened(out.p, key, nonce, back)) && json_parse(j, text, strlen(text))) { free(text); text = NULL; }
    } else if (f.status == 404) *why = "its software is older and cannot do this yet";
    else if (f.status == 403) *why = "it did not take the request; the clock of one of the two may be wrong";
    crypto_wipe(key, sizeof key); buf_free(&q); buf_free(&body); buf_free(&out);
    return text;
}

/* ---------------------------------------------------------------- their rooms */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct peer { char node[64], room[96]; } rooms[PEERS]; static int nrooms, reading; static long long read_at;

static int members(struct peer *p)          /* those of the network heard from lately, without rooms */
{
    char m[2048]; struct json j = { 0 }; int n = 0;
    arb_members_json(m, sizeof m);
    if (!json_parse(&j, m, strlen(m))) JSON_EACH(&j, 0, k) if (n < PEERS && json_str(&j, json_get(&j, k, "node"), p[n].node, sizeof p[n].node)) p[n++].room[0] = 0;
    json_free(&j);
    return n;
}
static void *read_rooms(void *arg)
{
    struct peer p[PEERS]; int n = members(p); struct buf q = { 0 }; const char *why; (void)arg;
    puts_(&q, "\"do\":\"room\"");
    for (int i = 0; i < n; i++) {
        struct json j = { 0 }; char *text = ask(p[i].node, &q, NULL, &j, &why);
        if (text) json_str(&j, json_get(&j, 0, "room"), p[i].room, sizeof p[i].room);
        json_free(&j); free(text);
    }
    buf_free(&q);
    pthread_mutex_lock(&lock);
    memcpy(rooms, p, sizeof rooms); nrooms = n; reading = 0; read_at = limit_now();
    pthread_mutex_unlock(&lock);
    return NULL;
}
void peers_fresh(void)
{
    struct peer p[PEERS]; pthread_t t; int n = members(p);
    pthread_mutex_lock(&lock);
    if (n && !reading && (n != nrooms || limit_now() - read_at > FRESH_MS) && !pthread_create(&t, NULL, read_rooms, NULL)) { pthread_detach(t); reading = 1; }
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

/* ---------------------------------------------------------------- something said there */

struct saying { struct peer to; const struct buf *q; const struct limit *l; pthread_t t; int on; char no[120]; };      /* no: "" it is said there */
static void *say_there(void *arg)
{
    struct saying *s = arg; const char *why; struct json j = { 0 }; char *text = ask(s->to.node, s->q, s->l, &j, &why);
    if (!text) snprintf(s->no, sizeof s->no, "%s", why);
    else if (!json_bool(&j, json_get(&j, 0, "said"), 0) && !json_str(&j, json_get(&j, 0, "no"), s->no, sizeof s->no)) snprintf(s->no, sizeof s->no, "it did not say why");
    json_free(&j); free(text);
    return NULL;
}
void peers_say(const char *name, const char *text, const struct limit *l, struct buf *b)
{
    struct saying s[PEERS]; struct peer p[PEERS]; char node[64] = "", room[96]; struct buf q = { 0 }; int n = named(p), k = 0;
    if (name) peers_node(name, node);
    web_note(room, sizeof room);
    puts_(&q, "\"do\":\"say\",\"from\":"); put_json(&q, room); puts_(&q, ",\"text\":"); put_json(&q, text);
    for (int i = 0; i < n; i++) if (!name || !strcmp(p[i].node, node)) {        /* all at the same time: it is one announcement */
        s[k] = (struct saying){ .to = p[i], .q = &q, .l = l }; s[k].on = !pthread_create(&s[k].t, NULL, say_there, &s[k]);
        if (!s[k].on) say_there(&s[k]);
        k++;
    }
    for (int i = 0; i < k; i++) if (s[i].on) pthread_join(s[i].t, NULL);
    for (int no = 0; no < 2; no++) {
        int c = 0; puts_(b, no ? ",\"not_said_at\":[" : "{\"said_at\":[");
        for (int i = 0; i < k; i++) if (!s[i].no[0] == !no) {
            if (c++) puts_(b, ",");
            if (no) puts_(b, "{\"echo\":");
            put_json(b, s[i].to.room);
            if (no) { puts_(b, ",\"why\":"); put_json(b, s[i].no); puts_(b, "}"); }
        }
        puts_(b, "]");
    }
    if (!k) puts_(b, ",\"error\":\"there is no such Echo now\"");
    puts_(b, "}"); buf_free(&q);
}

/* ---------------------------------------------------------------- being asked */

/* 1: a request with this nonce was not taken before.  Those too old to be taken anyway are forgotten */
static int first_time(const uint8_t nonce[NONCE])
{
    static struct { uint8_t nonce[NONCE]; long long until; } had[32]; int free_ = -1, first = 1;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < 32; i++) if (had[i].until < limit_now()) free_ = i; else if (!memcmp(had[i].nonce, nonce, NONCE)) first = 0;
    if (first && free_ >= 0) { memcpy(had[free_].nonce, nonce, NONCE); had[free_].until = limit_now() + 2 * SKEW_S * 1000LL + 1000; }
    pthread_mutex_unlock(&lock);
    return first && free_ >= 0;
}
static const char *say_here(const struct json *j)      /* NULL, or why not */
{
    char text[PEERS_TEXT + 1], from[96], all[sizeof text + sizeof from + 16];
    if (!direct_running()) return "it answers through Home Assistant, which makes its announcements";
    pthread_mutex_lock(&core_lock); int dnd = core_dnd(-1); pthread_mutex_unlock(&core_lock);
    if (dnd) return "do not disturb is on there";
    if (!json_str(j, json_get(j, 0, "text"), text, sizeof text) || !text[0]) return "there was nothing to say";
    json_str(j, json_get(j, 0, "from"), from, sizeof from);
    snprintf(all, sizeof all, "%s%s: %s", from[0] ? "From " : "Announcement", from, text);
    tools_say(ITEM_NOTE, all);
    return NULL;
}
int peers_answer(const char *body, struct buf *out)
{
    uint8_t key[32], nonce[NONCE], mine[NONCE]; struct json j = { 0 }; struct buf a = { 0 }; char what[16], to[64], room[96]; int rc = -1;
    if (arb_derive(LABEL, key)) return -1;
    char *text = opened(body, key, NULL, nonce);
    if (!text || json_parse(&j, text, strlen(text))) goto out;
    long long off = (long long)time(NULL) - json_int(&j, json_get(&j, 0, "at"), 0);
    json_str(&j, json_get(&j, 0, "to"), to, sizeof to); json_str(&j, json_get(&j, 0, "do"), what, sizeof what);
    if (strcmp(to, core_node_name()) || off > SKEW_S || off < -SKEW_S) goto out;
    if (!strcmp(what, "room")) { web_note(room, sizeof room); puts_(&a, "{\"room\":"); put_json(&a, room); puts_(&a, "}"); }
    else if (strcmp(what, "say")) puts_(&a, "{\"no\":\"its software is older and cannot do this yet\"}");
    else if (!first_time(nonce)) goto out;
    else { const char *no = say_here(&j); if (no) { puts_(&a, "{\"no\":"); put_json(&a, no); puts_(&a, "}"); } else puts_(&a, "{\"said\":true}"); }
    seal(out, key, nonce, &a, mine);
    rc = out->bad ? -1 : 0;
out:
    crypto_wipe(key, sizeof key); json_free(&j); free(text); buf_free(&a);
    return rc;
}
