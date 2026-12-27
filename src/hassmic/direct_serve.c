/* The Echo as an MCP server (Model Context Protocol) in direct mode: Claude Code or any other program that speaks it can have
 * something said here, set a timer, play the radio, read the senses.  The tools are those the AIs have (direct_tools.c); the ones of
 * connected services are not lent on, nor are Drop In, which opens the microphones, and the user's phone.
 *
 * Off until switched on, and then for whoever has a token.  Only their hashes are kept (state/direct-serve).  It comes over plain
 * HTTP, as the settings page does, so it is for the home network.
 *
 * "Streamable HTTP", each POST to /mcp answered at once as JSON: no sessions and no streams.  Both kinds of client are served
 * (direct_mcp.c has the difference): those that greet, and those of 2026-07-28 and later, whose headers have to say the same as the body.
 *
 * A program that connects itself ("connect") lends the AIs tools of its own.  It may be behind a firewall, so the Echo never goes to
 * it: it comes for what is asked of it ("wait") and sends each answer as a request of its own (direct_held.c) */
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

/* state/direct-serve has a line for each: its hash, and for a program that connected itself a space and its name.  The one the
 * settings page shows has no name */
#define KEPT 1024
#define CODE_MS (10 * 60 * 1000)             /* tests: HASSMIC_SERVE_CODE_MS */
#define EACH_LINE(all, l) for (char *s_, *l = strtok_r(all, "\n", &s_); l; l = strtok_r(NULL, "\n", &s_)) if (strlen(l) >= 64)
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* the file while it is written anew, and the code */
static char code[65]; static long long code_end;               /* the hash of what a program may connect itself with, until then */
static int joined;                          /* how many did since the start: the page that shows the code waits for one more */

static void hash_of(const char *token, char hex[65])
{
    uint8_t h[32]; crypto_blake2b(h, sizeof h, (const uint8_t *)token, strlen(token));
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
}
static void fresh(char token[SERVE_TOKEN])
{
    uint8_t raw[16]; ws_random(raw, sizeof raw); int n = snprintf(token, SERVE_TOKEN, "echo_");
    for (size_t i = 0; i < sizeof raw; i++) n += snprintf(token + n, SERVE_TOKEN - (size_t)n, "%02x", raw[i]);
}
static void kept(char all[KEPT]) { char p[300]; state_path(p, sizeof p, "direct-serve"); FILE *f = fopen(p, "r"); size_t n = f ? fread(all, 1, KEPT - 1, f) : 0; if (f) fclose(f); all[n] = 0; }
static const char *name_of(const char *line) { return line[64] ? line + 65 : ""; }
static int keep(const char *name, const char *token)        /* NAME's line goes, and with a TOKEN it has a new one */
{
    char p[300], all[KEPT], out[KEPT + 140], hex[65]; int n = 0; state_path(p, sizeof p, "direct-serve"); out[0] = 0;
    pthread_mutex_lock(&lock); kept(all);
    EACH_LINE(all, l) if (strcmp(name_of(l), name)) n += snprintf(out + n, sizeof out - (size_t)n, "%s\n", l);
    if (token) { hash_of(token, hex); n += snprintf(out + n, sizeof out - (size_t)n, name[0] ? "%s %s\n" : "%s\n", hex, name); }
    int rc = statefile_write(p, 0600, out, (size_t)n); pthread_mutex_unlock(&lock);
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
    direct_connection(name, NULL, 0, err, sizeof err); held_end(name);
    return keep(name, NULL);
}
int serve_switch(int on, char token[SERVE_TOKEN])
{
    char p[300], all[KEPT]; state_path(p, sizeof p, "direct-serve");
    if (on) { fresh(token); return keep("", token); }
    kept(all);
    EACH_LINE(all, l) if (*name_of(l)) serve_forget(name_of(l));
    return unlink(p) && serve_on() ? -1 : 0;
}
static int allowed(const char *token, char name[64])        /* NAME: whose it is, "" the one the settings page shows */
{
    char all[KEPT], hex[65]; int ok = 0; kept(all); hash_of(token, hex);
    EACH_LINE(all, l) if (!crypto_verify64((const uint8_t *)l, (const uint8_t *)hex)) { ok = 1; snprintf(name, 64, "%s", name_of(l)); }
    return ok;
}
void serve_programs(struct buf *b, int there)
{
    char all[KEPT]; int n = 0; kept(all); puts_(b, "[");
    EACH_LINE(all, l) if (*name_of(l) && (!there || held_there(name_of(l)))) { if (n++) puts_(b, ","); put_json(b, name_of(l)); }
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

static int call(const struct json *j, int params, struct buf *b)      /* -1: there is no such tool */
{
    char name[64], place[100]; struct buf told = { 0 }; struct json t = { 0 }; const struct limit l = { NULL, limit_now() + CALL_MS };
    if (!json_str(j, json_get(j, params, "name"), name, sizeof name) || !tools_have(name, FOR_PROGRAM)) return -1;
    int args = json_get(j, params, "arguments"); direct_place(place, sizeof place);
    tools_run(name, FOR_PROGRAM, 0, 0, NULL, j, json_type(j, args) == J_OBJ ? args : -1, place, &l, &told);
    int no = !told.p || json_parse(&t, told.p, told.n) || json_get(&t, 0, "error") >= 0;
    puts_(b, "\"content\":[{\"type\":\"text\",\"text\":"); put_json(b, told.p ? told.p : ""); puts_(b, "}],\"isError\":"); puts_(b, no ? "true" : "false");
    b->bad |= told.bad; json_free(&t); buf_free(&told);
    return 0;
}

/* What is not of MCP, for a program that lends the Echo tools of its own.
 *
 * "connect", with the code of the settings page as its token: the program says its "title", and gets a token of its own and the "name" by
 * which the Echo is found in the network.  It is a connection from then on (direct_mcp.c), at an address that says that it comes to the Echo.
 * 0, or -1 and WHY */
static void held_url(const char *name, char url[100]) { snprintf(url, 100, HELD_URL "%s", name); }
static int join(const struct json *j, int params, struct buf *r, char *why, size_t cap)
{
    char title[64], url[100], token[SERVE_TOKEN], name[80];
    if (conf_take(j, params, "title", 0, title, sizeof title) || !title[0]) { snprintf(why, cap, "it takes a \"title\""); return -1; }
    if (programs(title) >= MCP_CONNS) { snprintf(why, cap, "at most %d programs: disconnect one on the settings page first", MCP_CONNS); return -1; }
    held_url(title, url);
    if (direct_connection(title, url, 1, why, cap)) return -1;
    held_end(title);                        /* (one of that name from before waits no longer) */
    fresh(token);
    if (keep(title, token)) { snprintf(why, cap, "the Echo could not save it"); return -1; }
    pthread_mutex_lock(&lock); joined++; pthread_mutex_unlock(&lock);
    fprintf(stderr, "serve: the program \"%s\" connected itself\n", title);
    direct_local_name(name, sizeof name);
    puts_(r, "\"token\":"); put_json(r, token); puts_(r, ",\"name\":"); put_json(r, name); crypto_wipe(token, sizeof token);
    return 0;
}
/* "wait", with its own token: what the Echo asks of it meanwhile, as "requests", or none after half a minute.  A program that was away
 * has its tools read anew.  And its notes and answers, which are MCP's own */
static int wait_for(const struct served *q, const char *by, struct buf *r, char *why, size_t cap)
{
    char url[100]; unsigned turn; held_url(by, url);
    if (!by[0]) { snprintf(why, cap, "only a program that connected itself with a code has a connection of its own"); return -1; }
    if (held_sit(by, &turn) && direct_connection(by, url, 0, why, cap)) { held_end(by); return -1; }
    puts_(r, "\"requests\":["); held_wait(by, turn, q->gone, q->arg, r); puts_(r, "]");
    return 0;
}
static void told(const char *by, const struct json *j, const char *body)
{
    char url[100], err[200]; long long id = json_int(j, json_get(j, 0, "id"), 0);
    if (!by || !by[0]) return;
    if (json_streq(j, json_get(j, 0, "method"), "notifications/tools/list_changed")) { held_url(by, url); direct_connection(by, url, 0, err, sizeof err); }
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
    else if (!strcmp(method, "tools/call")) no = call(j, params, &r) ? -32602 : 0;
    else if (!strcmp(method, "connect")) no = (by ? snprintf(why, sizeof why, "this program is older than the Echo's software: connect it again, with a new line from the Echo's settings page"), 1 : join(j, params, &r, why, sizeof why)) ? -32602 : 0;
    else if (!strcmp(method, "wait")) no = wait_for(q, by, &r, why, sizeof why) ? -32602 : 0;
    else if (!strcmp(method, "disconnect")) no = serve_forget(by) ? snprintf(why, sizeof why, "only a program that connected itself can leave"), -32602 : 0;
    else if (strcmp(method, "ping")) no = -32601;
    if (no) { error(b, j, 0, no, no == -32601 ? "Method not found" : why[0] ? why : "Unknown tool"); puts_(b, "}}"); buf_free(&r); return no == -32601 && newest ? 404 : 200; }
    puts_(b, "{\"jsonrpc\":\"2.0\",\"id\":"); wire_raw(b, j, json_get(j, 0, "id")); puts_(b, ",\"result\":{");
    if (newest) { puts_(b, "\"resultType\":\"complete\""); if (strcmp(method, "tools/call")) puts_(b, ",\"ttlMs\":60000,\"cacheScope\":\"private\""); if (r.n) puts_(b, ","); }
    put(b, r.p, r.n); b->bad |= r.bad; puts_(b, "}}"); buf_free(&r);
    return 200;
}
int serve_answer(const struct served *q, struct buf *out)
{
    struct json j = { 0 }; int status; char name[64]; const char *by = name;
    if (!direct_running() || !serve_on()) return 404;
    if (q->origin) return 403;              /* (a page somewhere else in a browser of the home must not reach it) */
    if (coded(q->token)) by = NULL; else if (!allowed(q->token, name)) return 401;
    if (json_parse(&j, q->body, strlen(q->body))) { puts_(out, "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}"); json_free(&j); return 400; }
    status = answer(q, by, &j, out); json_free(&j);
    return out->bad ? 503 : status;
}
