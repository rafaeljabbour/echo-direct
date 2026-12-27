/* The Echo as an MCP server (Model Context Protocol) in direct mode: Claude Code or any other program that speaks it can have
 * something said here, set a timer, play the radio, read the senses.  The tools are those the AIs have (direct_tools.c); the ones of
 * connected services are not lent on, nor are Drop In, which opens the microphones, and the user's phone.
 *
 * Off until switched on, and then for whoever has the token.  Only its hash is kept (state/direct-serve).  It comes over plain
 * HTTP, as the settings page does, so it is for the home network.
 *
 * "Streamable HTTP", each POST to /mcp answered at once as JSON: no sessions and no streams.  Both kinds of client are served
 * (direct_mcp.c has the difference): those that greet, and those of 2026-07-28 and later, whose headers have to say the same as the body */
#include "direct_serve.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "core.h"
#include "direct.h"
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

/* ---------------------------------------------------------------- the token */

static void state_path(char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/direct-serve", d ? d : "/data/local/hassmic/state"); }
static void hash_of(const char *token, char hex[65])
{
    uint8_t h[32]; crypto_blake2b(h, sizeof h, (const uint8_t *)token, strlen(token));
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
}
int serve_on(void) { char p[300]; state_path(p, sizeof p); return !access(p, F_OK); }
int serve_switch(int on, char token[SERVE_TOKEN])
{
    char p[300], hex[65]; uint8_t raw[16]; state_path(p, sizeof p);
    if (!on) return unlink(p) && serve_on() ? -1 : 0;
    ws_random(raw, sizeof raw); int n = snprintf(token, SERVE_TOKEN, "echo_");
    for (size_t i = 0; i < sizeof raw; i++) n += snprintf(token + n, SERVE_TOKEN - (size_t)n, "%02x", raw[i]);
    hash_of(token, hex);
    return statefile_write(p, 0600, hex, 64);
}
static int allowed(const char *token)
{
    char p[300], kept[65] = "", hex[65]; state_path(p, sizeof p); FILE *f = fopen(p, "r");
    if (!f) return 0;
    size_t n = fread(kept, 1, 64, f); fclose(f); hash_of(token, hex);
    return n == 64 && !crypto_verify64((const uint8_t *)kept, (const uint8_t *)hex);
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
    tools_run(name, FOR_PROGRAM, 0, NULL, j, json_type(j, args) == J_OBJ ? args : -1, place, &l, &told);
    int no = !told.p || json_parse(&t, told.p, told.n) || json_get(&t, 0, "error") >= 0;
    puts_(b, "\"content\":[{\"type\":\"text\",\"text\":"); put_json(b, told.p ? told.p : ""); puts_(b, "}],\"isError\":"); puts_(b, no ? "true" : "false");
    b->bad |= told.bad; json_free(&t); buf_free(&told);
    return 0;
}

static int answer(const struct served *q, const struct json *j, struct buf *b)
{
    char method[64], version[24] = "", name[64]; int params = json_get(j, 0, "params"), meta = json_get(j, params, "_meta");
    if (json_type(j, 0) != J_OBJ) { error(b, j, 0, -32600, "one request at a time, as an object"); puts_(b, "}}"); return 400; }
    if (!json_str(j, json_get(j, 0, "method"), method, sizeof method) || !strncmp(method, "notifications/", 14)) return 202;      /* an answer, or a note: nothing here waits for one */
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
    else if (strcmp(method, "ping")) no = -32601;
    if (no) { error(b, j, 0, no, no == -32601 ? "Method not found" : "Unknown tool"); puts_(b, "}}"); buf_free(&r); return no == -32601 && newest ? 404 : 200; }
    puts_(b, "{\"jsonrpc\":\"2.0\",\"id\":"); wire_raw(b, j, json_get(j, 0, "id")); puts_(b, ",\"result\":{");
    if (newest) { puts_(b, "\"resultType\":\"complete\""); if (strcmp(method, "tools/call")) puts_(b, ",\"ttlMs\":60000,\"cacheScope\":\"private\""); if (r.n) puts_(b, ","); }
    put(b, r.p, r.n); b->bad |= r.bad; puts_(b, "}}"); buf_free(&r);
    return 200;
}
int serve_answer(const struct served *q, struct buf *out)
{
    struct json j = { 0 }; int status;
    if (!direct_running() || !serve_on()) return 404;
    if (q->origin) return 403;              /* (a page somewhere else in a browser of the home must not reach it) */
    if (!allowed(q->token)) return 401;
    if (json_parse(&j, q->body, strlen(q->body))) { puts_(out, "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}"); json_free(&j); return 400; }
    status = answer(q, &j, out); json_free(&j);
    return out->bad ? 503 : status;
}
