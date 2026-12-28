/* The Echo as an MCP server (Model Context Protocol) in direct mode: Claude Code or any other program that speaks it can have
 * something said here, set a timer, play the radio, read the senses.  The tools are those the AIs have (direct_tools.c); the ones of
 * connected services are not lent on, nor are Drop In, which opens the microphones, and the user's phone.
 *
 * Off until switched on, and then for whoever has the token, of which only the hash is kept (state/direct-serve).  It comes over plain
 * HTTP, as the settings page does, so it is for the home network.
 *
 * "Streamable HTTP", each POST to /mcp answered at once as JSON: no sessions and no streams.  Both kinds of client are served
 * (direct_mcp.c has the difference): those that greet, and those of 2026-07-28 and later, whose headers have to say the same as the body.
 *
 * A program that connects itself ("connect") lends the AIs tools of its own.  It may be behind a firewall, so the Echo never goes to
 * it: it comes for what is asked of it ("wait") and sends each answer as a request of its own (direct_held.c).
 *
 * Such a program does what the Echo's answers say, so no token of its goes over the network, where whoever stands at the Echo's
 * address would get it.  Both prove with every request that they know its key, as the settings page does (web.c signed_ok):
 *
 *   the program     Authorization: Echo <start> <count> <nonce> <mac>
 *                   mac = BLAKE2b keyed with the key, 16 bytes, over "hassmic program ask 1", start, count, nonce and the body,
 *                   a line end between them
 *   the Echo        Echo-Proof: <mac>, over "hassmic program answer 1", that nonce, the HTTP status and the body
 *
 * start: a value this run of hassmic made up; count: one that the program did not send before, so a request heard in the network
 * is worth nothing a second time, after a restart neither.  A program that has them wrong gets 409 with the right ones, proven
 * like any answer.  nonce: the program's own, new with each request, so no old answer passes for this one's.
 *
 * The key is never sent either: "connect" is proven with the hash of the settings page's code, which came to the program by
 * the user's hand, and the key is made of that and the request's nonce on both sides */
#include "direct_serve.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "core.h"
#include "direct.h"
#include "direct_conf.h"
#include "direct_held.h"
#include "direct_limit.h"
#include "direct_mcp.h"
#include "direct_now.h"
#include "direct_peers.h"
#include "direct_tools.h"
#include "direct_wire.h"
#include "json.h"
#include "statefile.h"
#include "web.h"
#include "ws.h"
#include "../third_party/monocypher.h"

#define CALL_MS 20000                       /* one use of a tool */
#define META "io.modelcontextprotocol/"

/* ---------------------------------------------------------------- the tokens */

/* state/direct-serve has a line for each.  The token that the settings page shows: its hash.  A program that connected itself: its
 * key, a colon and its name.  (Hash, space, name: one that connected itself before 2026-12-28 with a token, which is taken no more) */
#define OWN ':'
#define KEPT 1024
#define CODE_MS (10 * 60 * 1000)             /* tests: HASSMIC_SERVE_CODE_MS */
#define EACH_LINE(all, l) for (char *s_, *l = strtok_r(all, "\n", &s_); l; l = strtok_r(NULL, "\n", &s_)) if (strlen(l) >= 64)
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* the file while it is written anew, and the code */
static char code[65]; static long long code_end;               /* the hash of what a program may connect itself with, until then */
static int joined;                          /* how many did since the start: the page that shows the code waits for one more */

static void hash_of(const char *token, char hex[65])
{
    uint8_t h[32]; crypto_blake2b(h, sizeof h, (const uint8_t *)token, strlen(token));
    hex_of(hex, h, sizeof h);
}
static void fresh(char token[SERVE_TOKEN])
{
    uint8_t raw[16]; ws_random(raw, sizeof raw); hex_of(token + snprintf(token, SERVE_TOKEN, "echo_"), raw, sizeof raw);
}
static void kept(char all[KEPT]) { char p[300]; state_path(p, sizeof p, "direct-serve"); FILE *f = fopen(p, "r"); size_t n = f ? fread(all, 1, KEPT - 1, f) : 0; if (f) fclose(f); all[n] = 0; }
static const char *name_of(const char *line) { return line[64] ? line + 65 : ""; }
/* What a program said of its requests in this run: the highest count, and which of the 64 up to it came (they arrive in any order) */
static struct { char name[64]; unsigned long long top, had; } counts[MCP_CONNS];
static char start[17];                      /* this run's, made up with the first request */
static int keep(const char *name, const char *hex)        /* NAME's line goes, and with HEX (a token's hash, a program's key) it has a new one */
{
    char p[300], all[KEPT], out[KEPT + 140]; int n = 0; state_path(p, sizeof p, "direct-serve"); out[0] = 0;
    pthread_mutex_lock(&lock); kept(all);
    EACH_LINE(all, l) if (strcmp(name_of(l), name)) n += snprintf(out + n, sizeof out - (size_t)n, "%s\n", l);
    if (hex) n += snprintf(out + n, sizeof out - (size_t)n, name[0] ? "%s%c%s\n" : "%s\n", hex, OWN, name);
    for (int i = 0; i < MCP_CONNS; i++) if (name[0] && !strcmp(counts[i].name, name)) counts[i].name[0] = 0;
    int rc = statefile_write(p, 0600, out, (size_t)n); pthread_mutex_unlock(&lock);
    crypto_wipe(all, sizeof all); crypto_wipe(out, sizeof out);
    return rc;
}
static int programs(const char *name)       /* how many connected themselves; that of NAME is not counted */
{
    char all[KEPT]; int n = 0; kept(all);
    EACH_LINE(all, l) n += *name_of(l) && strcmp(name_of(l), name);
    return n;
}
int serve_on(void) { char p[300]; state_path(p, sizeof p, "direct-serve"); return !access(p, F_OK); }
int serve_forget(const char *name)
{
    char err[200];
    if (!name[0] || programs(name) == programs("")) return -1;
    direct_connection(name, NULL, 0, err, sizeof err); held_end(name); now_forget(name);
    return keep(name, NULL);
}
int serve_switch(int on, char token[SERVE_TOKEN])
{
    char p[300], all[KEPT]; state_path(p, sizeof p, "direct-serve");
    if (on) { char hex[65]; fresh(token); hash_of(token, hex); return keep("", hex); }
    kept(all);
    EACH_LINE(all, l) if (*name_of(l)) serve_forget(name_of(l));
    return unlink(p) && serve_on() ? -1 : 0;
}
static int allowed(const char *token)       /* 1: the token that the settings page shows.  2: one of a program from before, or the code, sent as they are no more */
{
    char all[KEPT], hex[65]; int ok = 0; kept(all); hash_of(token, hex);
    EACH_LINE(all, l) if (l[64] != OWN && !crypto_verify64((const uint8_t *)l, (const uint8_t *)hex)) ok = l[64] ? 2 : 1;
    crypto_wipe(all, sizeof all);
    return ok;
}
void serve_programs(struct buf *b, int which)
{
    char all[KEPT]; int n = 0; kept(all); puts_(b, "[");
    EACH_LINE(all, l) if (*name_of(l) && (which == SERVE_ALL || (which == SERVE_OLD ? held_there(name_of(l)) == 1 : held_there(name_of(l))))) { if (n++) puts_(b, ","); put_json(b, name_of(l)); }
    puts_(b, "]");
}
int serve_joined(void) { pthread_mutex_lock(&lock); int n = joined; pthread_mutex_unlock(&lock); return n; }
int serve_code(char out[SERVE_TOKEN])
{
    char unseen[SERVE_TOKEN];
    if (!serve_on() && serve_switch(1, unseen)) return -1;
    fresh(out);
    pthread_mutex_lock(&lock); hash_of(out, code); code_end = limit_now() + (getenv("HASSMIC_SERVE_CODE_MS") ? atoll(getenv("HASSMIC_SERVE_CODE_MS")) : CODE_MS); pthread_mutex_unlock(&lock);
    return 0;
}
static int coded(const char *token)         /* it is the code, which is used up with that */
{
    char hex[65]; hash_of(token, hex);
    pthread_mutex_lock(&lock);
    int ok = code[0] && limit_now() < code_end && !crypto_verify64((const uint8_t *)code, (const uint8_t *)hex);
    if (ok) code[0] = 0;
    pthread_mutex_unlock(&lock);
    return ok;
}

/* ---------------------------------------------------------------- the proof */

static int unhex(uint8_t *out, const char *hex, size_t n)
{
    for (size_t i = 0; i < n; i++) { unsigned v; if (strspn(hex + 2 * i, "0123456789abcdef") < 2 || sscanf(hex + 2 * i, "%2x", &v) != 1) return -1; out[i] = (uint8_t)v; }
    return 0;
}
static void mac_of(const uint8_t key[32], const char *const part[], int parts, const char *body, size_t n, uint8_t mac[16])
{
    crypto_blake2b_ctx c; crypto_blake2b_keyed_init(&c, 16, key, 32);
    for (int i = 0; i < parts; i++) { crypto_blake2b_update(&c, (const uint8_t *)part[i], strlen(part[i])); crypto_blake2b_update(&c, (const uint8_t *)"\n", 1); }
    crypto_blake2b_update(&c, (const uint8_t *)body, n); crypto_blake2b_final(&c, mac);
}
static int sign(struct served *q, int status, const struct buf *out)        /* STATUS, and the answer has its proof */
{
    uint8_t mac[16]; char code[8]; snprintf(code, sizeof code, "%d", status);
    if (q->nonce[0] && !out->bad) { mac_of(q->key, (const char *const[]){ "hassmic program answer 1", q->nonce, code }, 3, out->p ? out->p : "", out->n, mac); hex_of(q->sign, mac, 16); }
    crypto_wipe(q->key, sizeof q->key);
    return status;
}
/* Who proves to know a key with q->proof.  1: the program NAME.  2: whoever has the code, which is used up with that.  3: NAME, but
 * the request is not of this run or not new: OUT says what is.  0: nobody.  From 1 on the answer is proven in turn (sign) */
static int proven(struct served *q, char name[64], struct buf *out)
{
    char at[20], count[24], nonce[36], sent[36], all[KEPT], *end; uint8_t key[32], mac[16], want[16]; int who = 0;
    if (sscanf(q->proof, "%19s %23s %35s %35s", at, count, nonce, sent) != 4 || strspn(count, "0123456789") != strlen(count) || strlen(nonce) != 32 || strlen(sent) != 32 || unhex(mac, nonce, 16) || unhex(mac, sent, 16)) return 0;
    const char *const part[] = { "hassmic program ask 1", at, count, nonce }; size_t n = strlen(q->body);
    kept(all);
    EACH_LINE(all, l) if (l[64] == OWN && !unhex(key, l, 32)) {
        mac_of(key, part, 4, q->body, n, want);
        if (!crypto_verify16(want, mac)) { who = 1; memcpy(q->key, key, 32); snprintf(name, 64, "%s", name_of(l)); }
    }
    crypto_wipe(all, sizeof all);
    pthread_mutex_lock(&lock);
    if (!start[0]) { uint8_t raw[8]; ws_random(raw, sizeof raw); hex_of(start, raw, sizeof raw); }
    if (who) {
        unsigned long long c = strtoull(count, &end, 10), back; int i = 0, spare = -1;
        for (; i < MCP_CONNS && strcmp(counts[i].name, name); i++) if (!counts[i].name[0]) spare = i;
        if (i == MCP_CONNS && (i = spare) >= 0) { snprintf(counts[i].name, sizeof counts[i].name, "%s", name); counts[i].top = counts[i].had = 0; }
        if (i < 0) { who = 0; crypto_wipe(q->key, sizeof q->key); }      /* (more names than programs: there are none such) */
        else if (strcmp(at, start) || *end || !c || c == ~0ull || (c <= counts[i].top && ((back = counts[i].top - c) >= 64 || counts[i].had >> back & 1))) {
            who = 3; puts_(out, "{\"start\":"); put_json(out, start); putf(out, ",\"count\":%llu}", counts[i].top);
        } else if (c > counts[i].top) { counts[i].had = c - counts[i].top >= 64 ? 1 : counts[i].had << (c - counts[i].top) | 1; counts[i].top = c; }
        else counts[i].had |= 1ull << back;
    } else if (code[0] && limit_now() < code_end && !unhex(key, code, 32)) {
        mac_of(key, part, 4, q->body, n, want);
        if (!crypto_verify16(want, mac)) { who = 2; code[0] = 0; memcpy(q->key, key, 32); }
    }
    pthread_mutex_unlock(&lock);
    crypto_wipe(key, sizeof key);
    if (who) snprintf(q->nonce, sizeof q->nonce, "%s", nonce);
    return who;
}

/* ---------------------------------------------------------------- the answers */

static const char *const versions[] = { MCP_NEWEST, MCP_GREETED, "2025-06-18", "2025-03-26" };     /* the first is the kind without a greeting */
static int known(const char *v) { for (size_t i = 0; i < sizeof versions / sizeof *versions; i++) if (!strcmp(versions[i], v)) return 1; return 0; }
static void put_versions(struct buf *b) { puts_(b, "["); for (size_t i = 0; i < sizeof versions / sizeof *versions; i++) { if (i) puts_(b, ","); put_json(b, versions[i]); } puts_(b, "]"); }

static int error(struct buf *b, const struct json *j, int status, int code, const char *why)     /* the object is left open */
{
    puts_(b, "{\"jsonrpc\":\"2.0\",\"id\":"); wire_raw(b, j, json_get(j, 0, "id")); putf(b, ",\"error\":{\"code\":%d,\"message\":", code); put_json(b, why);
    return status;
}
static void who(struct buf *b)              /* what it is, for the program and the AI in it */
{
    char room[96]; web_note(room, sizeof room);
    puts_(b, "\"instructions\":"); struct buf t = { 0 };
    puts_(&t, "The smart speaker \""); puts_(&t, core_name); puts_(&t, "\""); if (room[0]) { puts_(&t, " in this room: "); puts_(&t, room); }
    puts_(&t, ". What its tools call the user is whoever is near it. What it says or plays is heard in the room, also at night: only when that is wanted.");
    put_json(b, t.p ? t.p : ""); b->bad |= t.bad; buf_free(&t);
}
static void server(struct buf *b) { puts_(b, "{\"name\":\"echo-direct\",\"title\":"); put_json(b, core_name); puts_(b, ",\"version\":"); put_json(b, VERSION); puts_(b, "}"); }

static int call(const char *by, const struct json *j, int params, struct buf *b)      /* -1: there is no such tool */
{
    char name[64], place[100], said[PEERS_TEXT + 8]; struct buf told = { 0 }; struct json t = { 0 }; const struct limit l = { NULL, limit_now() + CALL_MS };
    if (!json_str(j, json_get(j, params, "name"), name, sizeof name) || !tools_have(name, FOR_PROGRAM)) return -1;
    int args = json_get(j, params, "arguments"); direct_place(place, sizeof place);
    if (!strcmp(name, "say")) { text_of(j, json_get(j, args, "message"), said, sizeof said); held_says(by, said); }      /* (first: it may be said before tools_run is back) */
    tools_run(name, FOR_PROGRAM, NULL, &(struct tool_call){ .j = j, .a = json_type(j, args) == J_OBJ ? args : -1, .place = place, .l = &l, .b = &told });
    int no = !told.p || json_parse(&t, told.p, told.n) || json_get(&t, 0, "error") >= 0;
    puts_(b, "\"content\":[{\"type\":\"text\",\"text\":"); put_json(b, told.p ? told.p : ""); puts_(b, "}],\"isError\":"); puts_(b, no ? "true" : "false");
    b->bad |= told.bad; json_free(&t); buf_free(&told);
    return 0;
}

/* What is not of MCP, for a program that lends the Echo tools of its own.
 *
 * "connect", proven with the code of the settings page: the program says its "title", and gets the "name" by which the Echo is found in
 * the network.  Its key from then on: BLAKE2b keyed with the code's hash, 32 bytes, over "hassmic program key 1", a line end and the
 * request's nonce.  It is a connection from then on (direct_mcp.c), at an address that says that it comes to the Echo.
 * 0, or -1 and WHY
 *
 * Its answer and each one to "wait" say which "desk" (desk/desk.py) belongs to this Echo: the "version" of the release and the file's
 * "sha256", both from the build, so signed with it.  The program finds the file itself, among the releases of the project it came from: the
 * Echo names no address, and so can hand it nothing but a release.  A build that is not published has none to name */
static void put_desk(struct buf *r)
{
    const char *e = getenv("HASSMIC_DESK");     /* (tests: the two, with a space between) */
#if defined(RELEASE) && defined(DESK_SHA256)
    if (!e) e = VERSION " " DESK_SHA256;
#endif
    char version[32], sum[65];
    if (!e || sscanf(e, "%31s %64s", version, sum) != 2) return;
    puts_(r, ",\"desk\":{\"version\":"); put_json(r, version); puts_(r, ",\"sha256\":"); put_json(r, sum); puts_(r, "}");
}
static void held_url(const char *name, char url[100]) { snprintf(url, 100, HELD_URL "%s", name); }
static int join(const struct served *q, const struct json *j, int params, struct buf *r, char *why, size_t cap)
{
    char title[64], url[100], hex[65], name[80]; uint8_t key[32]; crypto_blake2b_ctx c;
    if (conf_take(j, params, "title", 0, title, sizeof title) || !title[0]) { snprintf(why, cap, "it takes a \"title\""); return -1; }
    if (programs(title) >= MCP_CONNS) { snprintf(why, cap, "at most %d programs: disconnect one on the settings page first", MCP_CONNS); return -1; }
    held_url(title, url);
    if (direct_connection(title, url, 1, why, cap)) return -1;
    crypto_blake2b_keyed_init(&c, 32, q->key, 32); crypto_blake2b_update(&c, (const uint8_t *)"hassmic program key 1\n", 22);
    crypto_blake2b_update(&c, (const uint8_t *)q->nonce, strlen(q->nonce)); crypto_blake2b_final(&c, key);
    hex_of(hex, key, 32);
    int bad = keep(title, hex); crypto_wipe(key, sizeof key); crypto_wipe(hex, sizeof hex);
    if (bad) { snprintf(why, cap, "the Echo could not save it"); return -1; }
    held_end(title);                        /* (one of that name from before has no key any more: it waits no longer, and nothing waits for it) */
    pthread_mutex_lock(&lock); joined++; pthread_mutex_unlock(&lock);
    fprintf(stderr, "serve: the program \"%s\" connected itself\n", title);
    direct_local_name(name, sizeof name);
    puts_(r, "\"name\":"); put_json(r, name); put_desk(r);
    return 0;
}
/* "wait": what the Echo asks of it meanwhile, as "requests", or none after half a minute.  It waits anew at once, also while it works on them (direct_held.c).  A program that was away
 * has its tools read anew, and with that it knows that it has to tell anew what is so now ("notifications/now", direct_now.c).  "renews": it keeps itself at the Echo's version; one that does not say so is shown as old.  And its notes and answers, which are MCP's own */
static int wait_for(const struct served *q, const char *by, const struct json *j, int params, struct buf *r, char *why, size_t cap)
{
    char url[100]; unsigned turn; held_url(by, url);
    if (!by[0]) { snprintf(why, cap, "only a program that connected itself with a code has a connection of its own"); return -1; }
    if (held_sit(by, !!json_bool(j, json_get(j, params, "renews"), 0), &turn)) { now_forget(by); if (direct_connection(by, url, 0, why, cap)) { held_end(by); return -1; } }
    puts_(r, "\"requests\":["); held_wait(by, turn, q->gone, q->arg, r); puts_(r, "]"); put_desk(r);
    return 0;
}
static void told(const char *by, const struct json *j, const char *body)
{
    char url[100], err[200]; long long id = json_int(j, json_get(j, 0, "id"), 0);
    if (!by || !by[0]) return;
    if (json_streq(j, json_get(j, 0, "method"), "notifications/tools/list_changed")) { held_url(by, url); direct_connection(by, url, 0, err, sizeof err); }
    else if (json_streq(j, json_get(j, 0, "method"), "notifications/now")) now_told(by, j, json_get(j, 0, "params"));
    else if (json_get(j, 0, "method") < 0 && id) held_answer(by, id, body);
}

static int answer(const struct served *q, const char *by, const struct json *j, struct buf *b)
{
    char method[64], version[24] = "", name[64], why[300] = ""; int params = json_get(j, 0, "params"), meta = json_get(j, params, "_meta");
    if (json_type(j, 0) != J_OBJ) { error(b, j, 0, -32600, "one request at a time, as an object"); puts_(b, "}}"); return 400; }
    if (!json_str(j, json_get(j, 0, "method"), method, sizeof method) || !strncmp(method, "notifications/", 14)) { told(by, j, q->body); return 202; }      /* an answer, or a note */
    if (!by && strcmp(method, "connect")) return 401;      /* (the code is for that alone) */
    if (json_get(j, 0, "id") < 0) { error(b, j, 0, -32600, "a request needs an \"id\", such as 1"); puts_(b, "}}"); return 400; }      /* (202 would tell whoever wrote it by hand that it was done) */
    json_str(j, json_get(j, meta, META "protocolVersion"), version, sizeof version);
    const char *asked = version[0] ? version : q->version; int newest = !strcmp(asked, MCP_NEWEST);
    if (asked[0] && strcmp(method, "initialize") && !known(asked)) {
        error(b, j, 0, -32022, "Unsupported protocol version"); puts_(b, ",\"data\":{\"supported\":"); put_versions(b); puts_(b, ",\"requested\":"); put_json(b, asked); puts_(b, "}}}");
        return 400;
    }
    if (newest) {
        json_str(j, json_get(j, params, "name"), name, sizeof name);
        if (strcmp(q->version, asked) || strcmp(version, asked) || strcmp(q->method, method) || (!strcmp(method, "tools/call") && strcmp(q->name, name))) {
            error(b, j, 0, -32020, "the headers MCP-Protocol-Version, Mcp-Method and Mcp-Name have to say the same as the body"); puts_(b, "}}"); return 400;
        }
    }
    struct buf r = { 0 }; int no = 0;
    if (!strcmp(method, "initialize") && !newest) {
        json_str(j, json_get(j, params, "protocolVersion"), version, sizeof version);
        puts_(&r, "\"protocolVersion\":"); put_json(&r, known(version) && strcmp(version, MCP_NEWEST) ? version : MCP_GREETED);
        puts_(&r, ",\"capabilities\":{\"tools\":{}},\"serverInfo\":"); server(&r); puts_(&r, ","); who(&r);
    } else if (!strcmp(method, "server/discover")) {
        puts_(&r, "\"supportedVersions\":"); put_versions(&r); puts_(&r, ",\"capabilities\":{\"tools\":{}},\"_meta\":{\"" META "serverInfo\":"); server(&r); puts_(&r, "},"); who(&r);
    } else if (!strcmp(method, "tools/list")) { puts_(&r, "\"tools\":["); tools_list(&r, TOOLS_MCP, FOR_PROGRAM); puts_(&r, "]"); }
    else if (!strcmp(method, "tools/call")) no = call(by, j, params, &r) ? -32602 : 0;
    else if (!strcmp(method, "connect")) no = (by ? snprintf(why, sizeof why, "the code of the Echo's settings page connects a program, not a token"), 1 : join(q, j, params, &r, why, sizeof why)) ? -32602 : 0;
    else if (!strcmp(method, "wait")) no = wait_for(q, by, j, params, &r, why, sizeof why) ? -32602 : 0;
    else if (!strcmp(method, "disconnect")) no = serve_forget(by) ? snprintf(why, sizeof why, "only a program that connected itself can leave"), -32602 : 0;
    else if (strcmp(method, "ping")) no = -32601;
    if (no) { error(b, j, 0, no, no == -32601 ? "Method not found" : why[0] ? why : "Unknown tool"); puts_(b, "}}"); buf_free(&r); return no == -32601 && newest ? 404 : 200; }
    puts_(b, "{\"jsonrpc\":\"2.0\",\"id\":"); wire_raw(b, j, json_get(j, 0, "id")); puts_(b, ",\"result\":{");
    if (newest) { puts_(b, "\"resultType\":\"complete\""); if (strcmp(method, "tools/call")) puts_(b, ",\"ttlMs\":60000,\"cacheScope\":\"private\""); if (r.n) puts_(b, ","); }
    put(b, r.p, r.n); b->bad |= r.bad; puts_(b, "}}"); buf_free(&r);
    return 200;
}
int serve_answer(struct served *q, struct buf *out)
{
    struct json j = { 0 }; int status, who, old = 0; char name[64] = ""; const char *by = name;
    if (!direct_running() || !serve_on()) return 404;
    if (q->origin) return 403;              /* (a page somewhere else in a browser of the home must not reach it) */
    if (q->proof[0]) {
        if (!(who = proven(q, name, out))) return 401;
        if (who == 3) return sign(q, 409, out);
        if (who == 2) by = NULL;
    } else if (!(who = coded(q->token) ? 2 : allowed(q->token))) return 401;
    else old = who == 2;
    if (json_parse(&j, q->body, strlen(q->body))) { puts_(out, "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}"); json_free(&j); return sign(q, 400, out); }
    if (old) { status = error(out, &j, 200, -32600, "this program is older than the Echo's software: connect it again, with a new line from the Echo's settings page"); puts_(out, "}}"); }
    else status = answer(q, by, &j, out);
    json_free(&j);
    return sign(q, out->bad ? 503 : status, out);
}
