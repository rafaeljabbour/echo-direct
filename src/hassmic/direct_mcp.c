/* The hands of direct mode: tools of outside services for the AIs, by MCP (Model Context Protocol), such as Home
 * Assistant's.  The Echo is the client.  A question takes the lists of tools as they were read last; reading them is a
 * background thread's, so that a service that is off costs an answer nothing (mcp_fresh, mcp_about).
 *
 * The protocol, over "Streamable HTTP": every message a POST with JSON-RPC, answered by JSON or by an event stream.
 * There are two kinds of server (modelcontextprotocol.io, basic/versioning, "Backward Compatibility"):
 *   - 2026-07-28 and later: no greeting and no session; each request says its version in _meta and in headers
 *   - before: "initialize", then "notifications/initialized", and often a session that may run out (404)
 * The new kind is tried first; what a server of the old kind makes of that sends us to the greeting.
 *
 * A service that the Echo cannot reach, but that reaches the Echo, gets the same messages another way (direct_held.c): its
 * address begins with HELD_URL, and nothing but post() knows.
 *
 * All that comes from a service is untrusted.  Its list is checked piece by piece, because an AI refuses a whole question for
 * one bad schema in it; its texts go to the AI marked as data. */
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "direct_mcp.h"
#include "direct_events.h"
#include "direct_held.h"
#include "hash.h"
#include "http.h"
#include "logread.h"
#include "plugin_store.h"
#include "screen.h"
#include "../third_party/monocypher.h"

#define REPLY_MAX (512 * 1024)
#define CONNECT_S 3
#define LIST_S 10                           /* reading a list, all its pages */
#define SAYS_S 3                            /* and then what the service says of their use */
#define CALL_S 15                           /* one use of a tool */
#define FRESH_S 600                         /* a list older than this is read again */
#define AGAIN_S 30                          /* a service that failed is left alone for so long */
#define FIRST_MS 1500                       /* the longest wait of a question for a list never read before */
#define TOOLS_READ 128                      /* kept of one service, for the page */
#define TOOLS_GIVEN 40                      /* told to an AI, of all services: OpenAI takes 128 with the Echo's own, */
#define BYTES_GIVEN 24000                   /* and all of it is paid for with every question */
#define ABOUT_MAX 600                       /* of a description */
#define SCHEMA_MAX 4096
#define SAYS_MAX 4000                       /* of what a service says of the use of its tools, about 1,000 tokens */
#define RESULT_MAX 6000                     /* bytes of a result that the AI is given */
#define MIRRORS 8                           /* arguments a tool wants as headers too */

/* What became of a request, by the words the settings page knows */
enum { OK, REACH, CERT, KEY, WHERE, DOWN, REFUSED, ODD, CUT };
static const char *const outcome[] = { "none", "unreachable", "cert", "key", "address", "down", "refused", "odd", "cut" };


/* ---------------------------------------------------------------- one message and its answer */

struct says { char *text; int read; };      /* what a service says of the use of its tools, NULL nothing; read: it was found out now, else what was read before still holds */
struct link { char url[256], token[400], session[1024], version[16]; int greets, known, older, where; struct says *says; };
/* known: it answered once, the way GREETS says.  older: a Home Assistant without ASSIST, see read_list.  where: in which place it has its words (hello).
 * says: where the greeting puts them, only while its list is read */
enum { IN_PROMPT, IN_HELLO, NOWHERE };
#define ASSIST "/api/mcp/assist"

struct reply {
    int status, stream, done, big, sent;    /* sent: the tool's request may have reached the service */
    char session[1024]; int id;
    struct buf body; struct events in;
    struct json j; int result, code; char said[240];    /* tokens of J; the error's number (0 none) and words */
};
static void reply_free(struct reply *r) { json_free(&r->j); buf_free(&r->body); events_free(&r->in); memset(r, 0, sizeof *r); r->result = -1; }

/* Text of the service's made fit to be sent on: whole characters only, no control characters, no half of a surrogate pair and
 * no NUL in its escapes (an AI's server refuses the question for either), and not the token, should it come back */
static int hex4(const char *s) { for (int i = 0; i < 4; i++) if (!isxdigit((unsigned char)s[i])) return 0; return 1; }
static unsigned hexed(const char *s) { char t[5] = { s[0], s[1], s[2], s[3], 0 }; return (unsigned)strtoul(t, NULL, 16); }
static void clean(struct buf *b, const char *token)
{
    if (!b->p) return;
    for (size_t i = 0, k; i < b->n; i += k) {
        if (!(k = ps_utf8_char(b->p + i, b->n - i))) { b->p[i] = '?'; k = 1; }
        else if (k == 1 && ((unsigned char)b->p[i] < 0x20 || b->p[i] == 0x7f)) b->p[i] = ' ';
        else if (b->p[i] == '\\' && i + 1 < b->n) {
            k = 2;
            if (b->p[i + 1] != 'u' || i + 6 > b->n || !hex4(b->p + i + 2)) continue;
            unsigned v = hexed(b->p + i + 2); k = 6;
            if (v >= 0xD800 && v < 0xDC00 && i + 12 <= b->n && b->p[i + 6] == '\\' && b->p[i + 7] == 'u' && hex4(b->p + i + 8) && (hexed(b->p + i + 8) & 0xFC00) == 0xDC00) k = 12;
            else if (v >= 0xD800 && v < 0xE000) memcpy(b->p + i + 2, "fffd", 4);
            else if (!v) memcpy(b->p + i + 2, "0020", 4);
        }
    }
    mask_key(b->p, b->n, token);
}

/* An event: the answer, which is all that is wanted, or a note or question of the server's, passed over */
static int event(void *arg, struct buf *data)
{
    struct reply *r = arg; struct json j = { 0 };
    int mine = !json_parse(&j, data->p, data->n) && json_get(&j, 0, "method") < 0 && json_int(&j, json_get(&j, 0, "id"), -1) == r->id;
    json_free(&j);
    if (mine) { buf_free(&r->body); r->body = *data; memset(data, 0, sizeof *data); r->done = 1; }
    return mine;
}
static void on_field(void *arg, const char *name, const char *value)
{
    struct reply *r = arg;
    if (!name[0]) r->stream = 0;
    else if (!strcasecmp(name, "content-type")) r->stream = !strncasecmp(value, "text/event-stream", 17);
    else if (!strcasecmp(name, "mcp-session-id")) {
        size_t n = strlen(value); int ok = n && n < sizeof r->session;
        for (const char *c = value; *c; c++) ok &= *c > 0x20 && *c < 0x7f;
        snprintf(r->session, sizeof r->session, "%s", ok ? value : "");
    }
}
static int on_head(void *arg, int status, long long length) { struct reply *r = arg; r->status = status; r->big = length > REPLY_MAX; return r->big; }
static int on_data(void *arg, const void *d, size_t n)
{
    struct reply *r = arg;
    if (r->body.n + r->in.line.n + r->in.data.n + n > REPLY_MAX) { r->big = 1; return 1; }
    if (!r->stream) { put(&r->body, d, n); return r->body.bad; }
    return events_take(&r->in, d, n);
}

/* "NAME: VALUE" as a new string, the value encoded where a header cannot carry it as it is; NULL: no memory */
static char *header(const char *name, const char *v)
{
    size_t n = strlen(v), cap = strlen(name) + 4 * (n / 3 + 1) + 24; char *h = malloc(cap); int plain = 1;
    if (!h) return NULL;
    for (const char *c = v; *c; c++) plain &= *c >= 0x20 && *c < 0x7f;
    if (n && (v[0] == ' ' || v[n - 1] == ' ' || (!strncmp(v, "=?base64?", 9) && n > 10 && !strcmp(v + n - 2, "?=")))) plain = 0;
    if (plain) { snprintf(h, cap, "%s: %s", name, v); return h; }
    size_t at = (size_t)snprintf(h, cap, "%s: =?base64?", name);
    at += b64_encode(v, n, h + at, 0, 1); memcpy(h + at, "?=", 3);
    return h;
}

/* A request and its answer in R: an outcome.  ID 0: a note, which gets none.  PARAMS: its members, "" for none, each with a
 * comma after it.  MORE: NULL or headers of the tool's arguments.  Until END (now_ms) */
static int post(const struct link *l, const char *method, const char *tool, const char *params, char *const *more, int id, long long end, const volatile int *stop, struct reply *r)
{
    static const char *const accept = "Accept: application/json, text/event-stream";
    struct buf b = { 0 }; char auth[440], version[60], session[1060], what[80], last[230], err[300] = ""; char *name = NULL, url[256]; const char *h[9 + MIRRORS]; int n = 0, rc, out = ODD;
    const char *held = strncmp(l->url, HELD_URL, strlen(HELD_URL)) ? NULL : l->url + strlen(HELD_URL);
    reply_free(r); r->id = id; r->in = (struct events){ .most = REPLY_MAX, .event = event, .arg = r };
    snprintf(url, sizeof url, "%.*s", (int)(strlen(l->url) - (l->older ? strlen("/assist") : 0)), l->url);
    puts_(&b, "{\"jsonrpc\":\"2.0\",\"method\":\""); puts_(&b, method); puts_(&b, "\"");
    if (id) putf(&b, ",\"id\":%d", id);
    if (!l->greets) {
        puts_(&b, ",\"params\":{"); puts_(&b, params);
        puts_(&b, "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"" MCP_NEWEST "\",\"io.modelcontextprotocol/clientInfo\":{\"name\":\"hassmic\",\"version\":\"1\"},\"io.modelcontextprotocol/clientCapabilities\":{}}}");
    } else if (params[0]) { puts_(&b, ",\"params\":{"); put(&b, params, strlen(params) - 1); puts_(&b, "}"); }
    puts_(&b, "}");
    h[n++] = "Content-Type: application/json"; h[n++] = accept;
    if (l->token[0]) { snprintf(auth, sizeof auth, "Authorization: Bearer %s", l->token); h[n++] = auth; }
    if (!l->greets || strcmp(method, "initialize")) { snprintf(version, sizeof version, "MCP-Protocol-Version: %s", l->greets ? l->version : MCP_NEWEST); h[n++] = version; }
    if (l->session[0]) { snprintf(session, sizeof session, "Mcp-Session-Id: %s", l->session); h[n++] = session; }
    if (!l->greets) {
        snprintf(what, sizeof what, "Mcp-Method: %s", method); h[n++] = what;
        if (tool) { if ((name = header("Mcp-Name", tool))) h[n++] = name; else b.bad = 1; }
        for (int i = 0; more && i < MIRRORS && more[i]; i++) h[n++] = more[i];
    }
    h[n] = NULL;
    struct http q = { .url = url, .headers = h, .body = b.p, .body_len = b.n, .agent = "hassmic", .verify = 1, .connect_s = CONNECT_S, .stop = stop,
                      .head = on_head, .field = on_field, .data = on_data, .arg = r };
    for (int tries = 0; ; tries++) {
        q.total_s = limit_s(end);
        if (held && !b.bad) { r->status = 200; rc = held_ask(held, b.p, id, end, stop, &r->body, &q.sent, err, sizeof err) ? stop_is(stop) ? HTTP_CANCELLED : HTTP_FAILED : HTTP_OK; }
        else rc = b.bad ? HTTP_FAILED : http_run(&q, err, sizeof err);
        r->sent |= tool && q.sent;
        /* a server of the old kind may hang up in the middle and be asked for the rest: the stream after its last event */
        if (rc != HTTP_OK || !id || r->done || !r->stream || !l->greets || !r->in.id[0] || r->status != 200 || tries == 5) break;
        long wait = r->in.retry_ms > 200 ? r->in.retry_ms : 200;
        if (wait > end - limit_now() - 1000) break;
        while (wait > 0 && !stop_is(stop)) { usleep(50000); wait -= 50; }
        n = 0; h[n++] = "Accept: text/event-stream";
        if (l->token[0]) h[n++] = auth;
        h[n++] = version;
        if (l->session[0]) h[n++] = session;
        snprintf(last, sizeof last, "Last-Event-ID: %s", r->in.id); h[n++] = last; h[n] = NULL;
        q.body = NULL; q.body_len = 0; events_again(&r->in);
    }
    crypto_wipe(auth, sizeof auth); free(name); buf_free(&b);
    if (rc == HTTP_CANCELLED) return CUT;
    if (r->big) { snprintf(r->said, sizeof r->said, "its answer is longer than %d kB", REPLY_MAX >> 10); return ODD; }
    if (rc == HTTP_FAILED) { snprintf(r->said, sizeof r->said, "%s", err[0] ? err : "out of memory"); return http_cert_refused(err) ? CERT : REACH; }
    if (!id && r->status >= 200 && r->status < 300) return OK;
    clean(&r->body, l->token);
    int json = r->body.p && !json_parse(&r->j, r->body.p, r->body.n) && json_type(&r->j, 0) == J_OBJ, e = json ? json_get(&r->j, 0, "error") : -1;
    if (json_type(&r->j, e) == J_OBJ) { r->code = (int)json_int(&r->j, json_get(&r->j, e, "code"), -1); json_str(&r->j, json_get(&r->j, e, "message"), r->said, sizeof r->said); if (!r->code) r->code = -1; }
    else if (json) json_str(&r->j, json_get(&r->j, 0, "message"), r->said, sizeof r->said);
    else if (r->status >= 400 && r->body.p && !strchr(r->body.p, '<')) snprintf(r->said, sizeof r->said, "%.200s", r->body.p);
    ps_utf8_mend(r->said);                  /* (a cut in the middle of a character) */
    if (r->status == 401 || r->status == 403) out = KEY;
    else if (r->status == 404 || r->status == 405) out = r->code ? REFUSED : WHERE;
    else if (r->status >= 500) out = DOWN;
    else if (r->code || r->status == 429 || (r->status >= 400 && r->status < 500)) out = REFUSED;
    else if (r->status >= 200 && r->status < 300 && json && json_type(&r->j, r->result = json_get(&r->j, 0, "result")) == J_OBJ) out = OK;
    if (out == ODD && !r->said[0]) snprintf(r->said, sizeof r->said, r->status >= 300 && r->status < 400 ? "it sends us to another address (HTTP %d)" : "this is not an MCP server's answer (HTTP %d)", r->status);
    if (out != OK && !r->said[0]) snprintf(r->said, sizeof r->said, "HTTP %d", r->status);
    return out;
}

static size_t size_of(const struct json *j, int t) { return (size_t)(j->t[t].end - j->t[t].start); }
static int next_id(void)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static int id;
    pthread_mutex_lock(&m); id = id % 1000000000 + 1; int n = id; pthread_mutex_unlock(&m);
    return n;
}

/* What L says of itself, in its greeting or its answer to server/discover: the words an AI is to have on the use of its tools ("instructions"), or whether to look for them among its prompts */
static void hello(struct link *l, const struct reply *r)
{
    const struct json *j = &r->j; const int words = json_get(j, r->result, "instructions"), can = json_get(j, r->result, "capabilities");
    l->where = json_type(j, words) == J_STR && size_of(j, words) ? IN_HELLO : json_type(j, can) == J_OBJ && json_get(j, can, "prompts") < 0 ? NOWHERE : IN_PROMPT;
    if (!l->says) return;
    free(l->says->text); l->says->text = l->where == IN_HELLO ? wire_lines(j, words) : NULL; l->says->read = l->where != IN_PROMPT;
}

/* The greeting servers of the old kind want: L's session and version */
static int greet(struct link *l, long long end, const volatile int *stop, struct reply *r)
{
    static const char *const old[] = { MCP_GREETED, "2025-06-18", "2025-03-26", "2024-11-05" }; int ours = 0;
    l->greets = 1; l->session[0] = l->version[0] = 0;
    int rc = post(l, "initialize", NULL, "\"protocolVersion\":\"" MCP_GREETED "\",\"capabilities\":{},\"clientInfo\":{\"name\":\"hassmic\",\"version\":\"1\"},", NULL, next_id(), end, stop, r);
    if (rc) return rc;
    json_str(&r->j, json_get(&r->j, r->result, "protocolVersion"), l->version, sizeof l->version);
    for (size_t i = 0; i < sizeof old / sizeof *old; i++) ours |= !strcmp(l->version, old[i]);
    if (!ours) { snprintf(r->said, sizeof r->said, "it speaks another version of MCP (%.15s)", l->version); l->version[0] = 0; return ODD; }
    snprintf(l->session, sizeof l->session, "%s", r->session); hello(l, r);
    if ((rc = post(l, "notifications/initialized", NULL, "", NULL, 0, end, stop, r))) l->version[0] = l->session[0] = 0;      /* (greeted again next time) */
    return rc;
}

/* A request in whichever way the server speaks, found out with the first one.  A session that ran out is begun again: such
 * a request was not carried out, so it may be sent twice */
static int request(struct link *l, const char *method, const char *tool, const char *params, char *const *more, long long end, const volatile int *stop, struct reply *r)
{
    int rc;
    if (l->greets && !l->version[0] && (rc = greet(l, end, stop, r))) return rc;
    rc = post(l, method, tool, params, more, next_id(), end, stop, r);
    if (l->greets && l->session[0] && (r->status == 404 || (r->status == 400 && r->code != -32602))) {
        if ((rc = greet(l, end, stop, r))) return rc;
        rc = post(l, method, tool, params, more, next_id(), end, stop, r);
    } else if (!l->greets && !l->known && ((r->status >= 400 && r->status < 500 && rc != KEY && r->status != 429) || (rc == REFUSED && r->code))) {
        /* a server of the old kind, which knows no request before its greeting; one of the new kind has numbers of its own
         * for what it does not like, and names the versions it knows */
        int old = r->code > -32020 || r->code < -32099;
        if (r->code == -32022) JSON_EACH(&r->j, json_get(&r->j, json_get(&r->j, json_get(&r->j, 0, "error"), "data"), "supported"), k) { char v[16]; if (json_str(&r->j, k, v, sizeof v) && strcmp(v, MCP_GREETED) <= 0) old = 1; }
        if (old) {
            int was = rc; char said[sizeof r->said]; snprintf(said, sizeof said, "%s", r->said);
            if ((rc = greet(l, end, stop, r))) {
                l->greets = 0; l->version[0] = l->session[0] = 0;       /* (neither: the next try begins anew) */
                if (rc == WHERE || was == WHERE) { rc = WHERE; snprintf(r->said, sizeof r->said, "%s", said); }
                return rc;
            }
            rc = post(l, method, tool, params, more, next_id(), end, stop, r);
        }
    }
    if (!rc) l->known = 1;
    return rc;
}

/* ---------------------------------------------------------------- a list of tools, checked */

struct tool { char *name, *about, *schema, *names, *goes; char ai[64], title[64]; uint8_t kind[16]; int off, given, used_by; };   /* about, schema: JSON, sent on as they are.  ai: its name for the AIs, title: for people, "" none; names: MCP_NAMES, the inside of the array, NULL none; goes: MCP_GOES, NULL none; kind: of one that has it, a hash of all that programs which share it have alike */

static char *dup_n(const char *s, size_t n) { char *p = malloc(n + 1); if (p) { memcpy(p, s, n); p[n] = 0; } return p; }

/* A stranger's text for a screen: cut to its place and one line.  Control characters, and what ends a line or turns the writing around in Unicode's own ways, are a space;
 * of several spaces one stays */
static void cell(const struct json *j, int t, char *out, size_t cap)
{
    json_str(j, t, out, cap); char *to = out;
    for (const unsigned char *c = (const unsigned char *)out; *c; ) {
        const int odd = c[0] <= ' ' || c[0] == 0x7F ? 1 : c[0] == 0xC2 && c[1] >= 0x80 && c[1] < 0xA0 ? 2 : c[0] == 0xE2 && ((c[1] == 0x80 && c[2] >= 0xA8 && c[2] <= 0xAE) || (c[1] == 0x81 && c[2] >= 0xA6 && c[2] <= 0xA9)) ? 3 : 0;
        if (!odd) *to++ = (char)*c++; else { c += odd; if (to > out && to[-1] != ' ') *to++ = ' '; }
    }
    *to = 0;
}

/* A JSON string's text (as written, without its quotes) of at most MAX bytes: where to end it, never inside a character or an escape */
static size_t cut_at(const char *s, size_t n, size_t max)
{
    size_t i = 0, k;
    if (n <= max) return n;
    while (i < n) {
        if (s[i] == '\\') k = s[i + 1] != 'u' ? 2 : i + 12 <= n && (hexed(s + i + 2) & 0xFC00) == 0xD800 ? 12 : 6;
        else if (!(k = ps_utf8_char(s + i, n - i))) k = 1;
        if (i + k > max) break;
        i += k;
    }
    return i;
}

static int one_of(const char *s, const char *const *of) { for (; *of; of++) if (!strcmp(s, *of)) return 1; return 0; }
static int type_ok(const struct json *j, int t)
{
    static const char *const types[] = { "string", "number", "integer", "boolean", "object", "array", "null", NULL }; char v[12];
    return json_type(j, t) == J_STR && size_of(j, t) < sizeof v && json_str(j, t, v, sizeof v) && one_of(v, types);
}
/* Whether the AIs' services will take the schema T: one they do not makes them refuse the whole question.  CHAIN: reached from
 * the top by "properties" alone, the only place where an argument may ask to be a header too (HEADS, NH) */
static int schema_ok(const struct json *j, int t, int chain, char heads[][64], int *nh)
{
    static const char *const maps[] = { "properties", "$defs", "definitions", "patternProperties", "dependentSchemas", NULL }, *const lists[] = { "anyOf", "oneOf", "allOf", "prefixItems", NULL },
        *const one[] = { "items", "additionalProperties", "not", "if", "then", "else", "contains", "propertyNames", "unevaluatedItems", "unevaluatedProperties", NULL },
        *const words[] = { "description", "title", "format", "pattern", "$comment", NULL },
        *const numbers[] = { "minimum", "maximum", "exclusiveMinimum", "exclusiveMaximum", "multipleOf", "minLength", "maxLength", "minItems", "maxItems", "minProperties", "maxProperties", NULL };
    int ty = json_type(j, t), array = 0, items = 0;
    if (ty == J_TRUE || ty == J_FALSE) return !chain;
    if (ty != J_OBJ) return 0;
    for (int k = json_first(j, t), v; k >= 0; k = json_next(j, t, v)) {
        char key[40]; v = json_next(j, t, k); int vt = json_type(j, v);
        if (v < 0) return 0;
        json_str(j, k, key, sizeof key);
        if (!strcmp(key, "type")) {
            char s[12]; json_str(j, v, s, sizeof s); array |= !strcmp(s, "array");
            if (vt == J_ARR) { if (!json_len(j, v)) return 0; JSON_EACH(j, v, e) { if (!type_ok(j, e)) return 0; array |= json_streq(j, e, "array"); } }
            else if (!type_ok(j, v)) return 0;
        } else if (one_of(key, maps)) {
            int props = !strcmp(key, "properties");
            if (vt != J_OBJ) return 0;
            for (int n = json_first(j, v), s; n >= 0; n = json_next(j, v, s)) {
                char name[80]; s = json_next(j, v, n); json_str(j, n, name, sizeof name);
                if (props && (!name[0] || strlen(name) > 64 || strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != strlen(name))) return 0;
                if (!schema_ok(j, s, props && chain ? 2 : 0, heads, nh)) return 0;
            }
        } else if (one_of(key, lists)) {
            if (vt != J_ARR || !json_len(j, v)) return 0;
            JSON_EACH(j, v, e) if (!schema_ok(j, e, 0, heads, nh)) return 0;
        } else if (one_of(key, one)) { if (!schema_ok(j, v, 0, heads, nh)) return 0; items |= !strcmp(key, "items"); }
        else if (one_of(key, words)) { if (vt != J_STR) return 0; }
        else if (one_of(key, numbers)) { if (vt != J_NUM) return 0; }
        else if (!strcmp(key, "required")) { if (vt != J_ARR) return 0; JSON_EACH(j, v, e) if (json_type(j, e) != J_STR) return 0; }
        else if (!strcmp(key, "enum")) { if (vt != J_ARR || !json_len(j, v)) return 0; }
        else if (!strcmp(key, "$ref")) { char s[4]; if (vt != J_STR || !json_str(j, v, s, sizeof s) || s[0] != '#') return 0; }
        else if (!strcmp(key, "x-mcp-header")) {
            int is = json_get(j, t, "type"); char *s = heads[*nh];
            if (chain != 2 || *nh == MIRRORS || vt != J_STR || size_of(j, v) >= 48 || !json_str(j, v, s, 64) || !s[0] ||
                strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~") != strlen(s)) return 0;
            if (!json_streq(j, is, "string") && !json_streq(j, is, "integer") && !json_streq(j, is, "boolean")) return 0;
            for (int i = 0; i < *nh; i++) if (!strcasecmp(heads[i], s)) return 0;
            ++*nh;
        }
    }
    return !array || items;
}
/* The whole of a tool's schema as the AIs get it, NULL: they would not take it.  At its top they want an object with
 * properties and no choice between several */
static char *schema_of(const struct json *j, int t)
{
    char heads[MIRRORS + 1][64]; int nh = 0; struct buf b = { 0 };
    if (json_type(j, t) != J_OBJ || size_of(j, t) > SCHEMA_MAX || !json_streq(j, json_get(j, t, "type"), "object") || !schema_ok(j, t, 1, heads, &nh)) return NULL;
    if (json_get(j, t, "anyOf") >= 0 || json_get(j, t, "oneOf") >= 0 || json_get(j, t, "allOf") >= 0 || json_get(j, t, "not") >= 0 || json_get(j, t, "enum") >= 0) return NULL;
    puts_(&b, json_get(j, t, "properties") < 0 ? "{\"properties\":{}" : "{");
    for (int k = json_first(j, t), v; k >= 0; k = json_next(j, t, v)) {
        v = json_next(j, t, k);
        if (json_streq(j, k, "$schema") || json_streq(j, k, "$id")) continue;       /* (Gemini knows neither) */
        int str = json_type(j, v) == J_STR;
        if (b.n > 1) puts_(&b, ",");
        put(&b, j->s + j->t[k].start - 1, size_of(j, k) + 2); puts_(&b, ":"); put(&b, j->s + j->t[v].start - str, size_of(j, v) + 2 * (size_t)str);
    }
    puts_(&b, "}");
    if (b.bad) buf_free(&b);
    return b.p;
}

static void tools_free(struct tool *t, int n) { for (int i = 0; i < n; i++) { free(t[i].name); free(t[i].about); free(t[i].schema); free(t[i].names); free(t[i].goes); } free(t); }

/* L's tools into *OUT (tools_free), how many in *N; *BAD: left out, because no AI would take them or there are too many */
static int read_list(struct link *l, struct tool **out, int *n, int *bad, struct reply *r)
{
    long long end = limit_now() + LIST_S * 1000; struct buf cursor = { 0 }, was = { 0 }; int rc;
    struct tool *all = calloc(TOOLS_READ, sizeof *all); *out = NULL; *n = *bad = 0;
    if (!all) { snprintf(r->said, sizeof r->said, "out of memory"); return ODD; }
    for (int page = 0; ; page++) {
        rc = request(l, "tools/list", NULL, cursor.p ? cursor.p : "", NULL, end, NULL, r);
        /* Home Assistant before 2026.8 has "device control" and nothing else, at /api/mcp; later ones have everything there,
         * their own settings too, and device control at ASSIST, which is what the page's preset asks for */
        size_t ul = strlen(l->url), al = strlen(ASSIST);
        if (rc == WHERE && !page && !l->older && ul > al && !strcmp(l->url + ul - al, ASSIST)) { l->older = 1; if ((rc = request(l, "tools/list", NULL, "", NULL, end, NULL, r))) l->older = 0; }
        int list = rc ? -1 : json_get(&r->j, r->result, "tools"), next = rc ? -1 : json_get(&r->j, r->result, "nextCursor");
        if (!rc && json_type(&r->j, list) != J_ARR) { rc = ODD; snprintf(r->said, sizeof r->said, "it has no list of tools"); }
        if (rc) break;
        JSON_EACH(&r->j, list, t) {
            const struct json *j = &r->j; char name[136], *c = name; int nt = json_get(j, t, "name"), a = json_get(j, t, "description"), known = 0; struct tool *o = &all[*n];
            if (json_type(j, nt) != J_STR || size_of(j, nt) > 128 || !json_str(j, nt, name, sizeof name) || !name[0]) { ++*bad; continue; }
            while (*c > 0x20 && *c < 0x7f && *c != '"' && *c != '\\') c++;
            for (int i = 0; i < *n; i++) known |= !strcmp(all[i].name, name);
            if (*c || known || *n == TOOLS_READ || !(o->schema = schema_of(j, json_get(j, t, "inputSchema")))) { ++*bad; continue; }
            if (json_type(j, a) != J_STR || !size_of(j, a)) a = json_get(j, t, "title");
            int has = json_type(j, a) == J_STR; size_t al = has ? cut_at(j->s + j->t[a].start, size_of(j, a), ABOUT_MAX) : 0;
            o->name = strdup(name); o->about = malloc(al + 3);
            if (!o->name || !o->about) { free(o->name); free(o->about); free(o->schema); memset(o, 0, sizeof *o); ++*bad; continue; }
            o->about[0] = '"'; if (al) memcpy(o->about + 1, j->s + j->t[a].start, al);
            memcpy(o->about + 1 + al, "\"", 2); cell(j, json_get(j, t, "title"), o->title, sizeof o->title); ++*n;
            const int called = json_get(j, json_get(j, t, "_meta"), MCP_NAMES);
            const int goes = json_get(j, json_get(j, t, "_meta"), MCP_GOES), has_ = json_get(j, json_get(j, t, "inputSchema"), "properties"); char by[64];
            if (json_type(j, goes) == J_STR && size_of(j, goes) < sizeof by && (json_str(j, goes, by, sizeof by), !by[0] || (json_get(j, has_, by) >= 0 && json_get(j, has_, MCP_AT) < 0))) o->goes = strdup(by);
            if (json_type(j, called) == J_ARR && json_len(j, called) && size_of(j, called) <= SCHEMA_MAX) o->names = dup_n(j->s + j->t[called].start + 1, size_of(j, called) - 2);
        }
        if (json_type(&r->j, next) != J_STR || page == 19) break;
        buf_free(&was); was = cursor; memset(&cursor, 0, sizeof cursor);
        puts_(&cursor, "\"cursor\":"); put(&cursor, r->j.s + r->j.t[next].start - 1, size_of(&r->j, next) + 2); puts_(&cursor, ",");
        if (cursor.bad || (was.p && !strcmp(was.p, cursor.p))) break;       /* (it would go on for ever) */
    }
    buf_free(&cursor); buf_free(&was);
    if (rc) { tools_free(all, *n); *n = *bad = 0; } else *out = all;
    return rc;
}

/* S, to be freed or given back, in SAYS_MAX at most.  What is too long is mostly a list, before the rules or behind them: so both ends stay, and the middle goes, from the start of one line
 * that is not indented to the start of another, so that no entry is left in halves */
static char *fitted(char *s)
{
    const size_t n = s ? strlen(s) : 0, half = SAYS_MAX / 2 - 80; char *head = NULL, *tail = NULL; struct buf b = { 0 };
    if (n <= SAYS_MAX) return s;
    for (char *p = s; (p = strchr(p, '\n')); ) { const size_t at = (size_t)(++p - s); if (!*p || strchr(" \t\n", *p)) continue; if (at <= half) head = p; else if (at >= n - half) { tail = p; break; } }
    if (!tail) for (tail = s + n - half; ((unsigned char)*tail & 0xC0) == 0x80; ) tail++;
    if (!head) for (head = s + half; ((unsigned char)*head & 0xC0) == 0x80; ) head--;
    put(&b, s, (size_t)(head - s)); putf(&b, "[%zu bytes are left out here: what you miss may be among them]\n", (size_t)(tail - head)); puts_(&b, tail);
    free(s); if (b.bad) buf_free(&b);
    return b.p;
}

/* What L's service says of the use of its tools, into its `says`, once its list is read.  MCP has a field for that, "instructions".  A service without it may have it as a prompt, which are else
 * for a user to pick: it counts if it is the only one, takes no arguments and speaks in nobody's name but the AI's ("assistant"): what the user would say with it is a request, and nobody made it */
static void read_says(struct link *l, struct reply *r)
{
    const long long end = limit_now() + SAYS_S * 1000; struct says *const o = l->says; const struct json *const j = &r->j; struct buf ask = { 0 }, all = { 0 }; int rc;
    if (!l->greets) { if (!(rc = request(l, "server/discover", NULL, "", NULL, end, NULL, r))) hello(l, r); else if (rc != REFUSED && rc != WHERE) return; }
    if (l->where == IN_PROMPT) {
        if ((rc = request(l, "prompts/list", NULL, "", NULL, end, NULL, r))) { o->read = rc == REFUSED || rc == WHERE; return; }
        const int list = json_get(j, r->result, "prompts"), one = json_first(j, list), name = json_get(j, one, "name"); char its[136];
        o->read = 1;
        if (json_type(j, list) != J_ARR || json_len(j, list) != 1 || json_len(j, json_get(j, one, "arguments")) > 0 || json_type(j, name) != J_STR || size_of(j, name) > 128 || !json_str(j, name, its, sizeof its)) return;
        puts_(&ask, "\"name\":"); put_json(&ask, its); puts_(&ask, ",");
        if (!ask.bad && !(rc = request(l, "prompts/get", its, ask.p, NULL, end, NULL, r))) {
            JSON_EACH(j, json_get(j, r->result, "messages"), m) {
                char *t = json_streq(j, json_get(j, m, "role"), "assistant") ? wire_lines(j, json_get(j, json_get(j, m, "content"), "text")) : NULL;
                if (!t) { buf_free(&all); break; }
                if (all.n) puts_(&all, "\n");
                puts_(&all, t); free(t);
            }
            if (!all.bad) { o->text = all.p; all = (struct buf){ 0 }; }
        } else o->read = rc == REFUSED || rc == WHERE;
        buf_free(&ask); buf_free(&all);
    }
    o->text = fitted(o->text);
}

/* ---------------------------------------------------------------- the connections */

struct conn {
    unsigned id;                            /* this connection's for as long as it is there, whatever its title, place or list: no other ever has it */
    char title[80]; int on; char *off;      /* off: "\nname\nname\n", the tools switched off */
    struct link l;
    struct tool *tool; int n, bad; char *says;     /* says: of the use of its tools (read_says), NULL nothing */
    int loading, anew, reads, up, stale; long long read_at, again_at; long ms;    /* anew: asked for while it was loading, so once more after that: what it reads may be of before.  reads: finished, well or not.  up: the last thing it did was to answer */
    int why; char said[240];
};
static struct conn conns[MCP_CONNS]; static int nconns; static unsigned version = 1;     /* lock */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* never held while a service is asked */
unsigned mcp_version(void) { pthread_mutex_lock(&lock); unsigned v = version; pthread_mutex_unlock(&lock); return v; }

static struct conn *conn_of(const struct link *l)
{
    for (int i = 0; i < nconns; i++) if (!strcmp(conns[i].l.url, l->url) && !strcmp(conns[i].l.token, l->token)) return &conns[i];
    return NULL;
}
static void failed(struct conn *c, int why, const char *said)
{
    c->up = 0; c->why = why; c->again_at = limit_now() + AGAIN_S * 1000; snprintf(c->said, sizeof c->said, "%s", said);
}

/* A tool's own name, without what some services write before it: "media_player__play_media", since Home Assistant 2026.9 */
const char *mcp_own_name(const char *name) { const char *own = name; for (const char *p = name; (p = strstr(p, "__")); p++) if (p[2]) own = p + 2; return own; }

/* The names the AIs know the tools by, "home_assistant__TurnOn": the service's, so that they never clash with the Echo's own, then
 * the tool's, in the letters and the length both kinds of API take.  And which are told at all, within the limits (lock) */
static void prefix(int i, char *out, size_t cap)
{
    size_t n = 0;
    for (const char *c = conns[i].title; *c && n < 20; c++) if (isalnum((unsigned char)*c) && (unsigned char)*c < 0x80) out[n++] = (char)tolower((unsigned char)*c); else if (n && out[n - 1] != '_') out[n++] = '_';
    while (n && out[n - 1] == '_') n--;
    out[n] = 0;
    if (!n || isdigit((unsigned char)out[0])) snprintf(out, cap, "service_%d", i + 1);      /* (Gemini wants a letter first) */
    for (int k = 0; k < i; k++) { char other[32]; prefix(k, other, sizeof other); if (!strcmp(other, out)) { snprintf(out + strlen(out), cap - strlen(out), "_%d", i + 1); k = -1; } }      /* (from the first one on again: "Desk 3" may have that name) */
}
static int taken(const char *ai, int ci, int ti)
{
    for (int c = 0; c <= ci; c++) for (int t = 0; t < (c == ci ? ti : conns[c].n); t++) if (!strcmp(conns[c].tool[t].ai, ai)) return 1;
    return 0;
}
static int held(const struct link *l) { return !strncmp(l->url, HELD_URL, strlen(HELD_URL)); }
/* Where in S, T's schema, the list of the argument that it goes by stands: its inside, from *AT on; 0 none */
static size_t its_list(const struct tool *t, size_t *at)
{
    struct json j = { 0 }; size_t n = *at = 0;
    if (!json_parse(&j, t->schema, strlen(t->schema))) { const int e = json_get(&j, json_get(&j, json_get(&j, 0, "properties"), t->goes), "enum"); if (json_type(&j, e) == J_ARR) { *at = (size_t)j.t[e].start + 1; n = size_of(&j, e) - 2; } }
    json_free(&j);
    return n;
}
/* What makes T the same tool as another program's (MCP_GOES): the same name, words and shape, only that list may differ.  With other words it is another tool: what the AI reads of one is what each of them says */
static void kind_of(struct tool *t)
{
    crypto_blake2b_ctx h; size_t at, n = its_list(t, &at); if (!at) at = strlen(t->schema);
    crypto_blake2b_init(&h, sizeof t->kind);
    const char *const all[] = { t->name, t->about, t->goes };
    for (int i = 0; i < 3; i++) crypto_blake2b_update(&h, (const uint8_t *)all[i], strlen(all[i]) + 1);
    crypto_blake2b_update(&h, (const uint8_t *)t->schema, at); crypto_blake2b_update(&h, (const uint8_t *)"", 1); crypto_blake2b_update(&h, (const uint8_t *)t->schema + at + n, strlen(t->schema + at + n));
    crypto_blake2b_final(&h, t->kind);
}
/* The tool of a program that connected itself which T, one of program C's, is the same as.  NULL: none before it (lock) */
static const struct tool *shared(const struct conn *c, const struct tool *t)
{
    for (const struct conn *o = conns; t->goes && held(&c->l) && o < c; o++) for (int k = 0; held(&o->l) && k < o->n; k++) {
        const struct tool *x = &o->tool[k];
        if (x->given && x->goes && !memcmp(x->kind, t->kind, sizeof x->kind)) return x;
    }
    return NULL;
}
static void name_tools(void)
{
    int given = 0; size_t bytes = 0;
    for (int i = 0; i < nconns; i++) {
        struct conn *c = &conns[i]; char pre[32]; prefix(i, pre, sizeof pre);
        for (int k = 0; k < c->n; k++) {
            struct tool *t = &c->tool[k]; char mark[140], own[140]; const struct tool *same;
            snprintf(mark, sizeof mark, "\n%s\n", t->name); snprintf(own, sizeof own, "\n%s\n", mcp_own_name(t->name));       /* (what was switched off stays off when its service writes more before its name) */
            t->off = c->off && (strstr(c->off, mark) || strstr(c->off, own)); t->given = 0; if (t->goes) kind_of(t);
            if (c->on && !t->off && (same = shared(c, t))) { memcpy(t->ai, same->ai, sizeof t->ai); t->given = 1; continue; }      /* (told once, and paid for once) */
            size_t n = (size_t)snprintf(t->ai, 60, "%s__%s", pre, t->name); if (n > 59) n = 59;
            for (char *p = t->ai; *p; p++) if (!isalnum((unsigned char)*p) && *p != '_' && *p != '-') *p = '_';
            for (int v = 2; taken(t->ai, i, k) && v < 1000; v++) snprintf(t->ai + (n > 56 ? 56 : n), 8, "_%d", v);
            size_t size = strlen(t->about) + strlen(t->schema) + strlen(t->ai) + 60;
            t->given = c->on && !t->off && given < TOOLS_GIVEN && bytes + size <= BYTES_GIVEN;
            if (t->given) { given++; bytes += size; }
        }
    }
    version++;
}

/* The settings' connections taken over; one that is still there keeps what was read of it (lock) */
static void take_over(const struct json *c)
{
    struct conn now[MCP_CONNS]; int n = 0, same = 1; static unsigned ids;
    memset(now, 0, sizeof now);
    JSON_EACH(c, json_get(c, 0, "connections"), k) {
        struct conn *o = &now[n], *old; struct buf off = { 0 }; char name[136]; const char *t; if (n == MCP_CONNS) break;
        json_str(c, json_get(c, k, "url"), o->l.url, sizeof o->l.url); json_str(c, json_get(c, k, "key"), o->l.token, sizeof o->l.token);
        if (!o->l.url[0]) continue;
        if ((old = conn_of(&o->l))) { *o = *old; old->tool = NULL; old->says = NULL; old->n = 0; t = old->off; } else { o->id = ++ids; t = NULL; }
        char title[80]; json_str(c, json_get(c, k, "title"), title, sizeof title); int on = json_bool(c, json_get(c, k, "on"), 1);
        JSON_EACH(c, json_get(c, k, "off"), e) if (json_str(c, e, name, sizeof name) && name[0]) { puts_(&off, off.n ? "" : "\n"); puts_(&off, name); puts_(&off, "\n"); }
        same &= old == &conns[n] && !strcmp(title, o->title) && on == o->on && !strcmp(off.p ? off.p : "", t ? t : "");
        snprintf(o->title, sizeof o->title, "%s", title); o->on = on; o->off = off.p;
        if (old) old->l.url[0] = 0;         /* (the same address twice: the second is its own) */
        n++;
    }
    same &= n == nconns;
    for (int i = 0; i < nconns; i++) { free(conns[i].off); free(conns[i].says); tools_free(conns[i].tool, conns[i].n); }
    memcpy(conns, now, sizeof conns); nconns = n;
    if (!same) name_tools();
}

static int start(struct conn *c);
static void *load(void *arg)
{
    struct link *l = arg, was = *l; struct tool *t; int n, bad; struct reply r = { 0 }; long long at = limit_now(); struct says says = { 0 };
    l->says = &says; const int rc = read_list(l, &t, &n, &bad, &r); const long took = (long)(limit_now() - at);
    if (!rc && !held(l)) read_says(l, &r);         /* (a program that connected itself is asked for its tools and nothing else: docs/direct-inside.md) */
    l->says = NULL;
    pthread_mutex_lock(&lock);
    struct conn *c = conn_of(&was);
    if (c) {
        c->loading = 0; c->reads++; c->ms = took;
        if (rc) { failed(c, rc, r.said); c->l = was; c->l.greets = c->l.known = c->l.older = c->l.where = 0; c->l.session[0] = c->l.version[0] = 0; }     /* the next one begins anew */
        else {
            tools_free(c->tool, c->n); c->tool = t; c->n = n; c->bad = bad; t = NULL; n = 0;
            if (says.read) { free(c->says); c->says = says.text; says.text = NULL; }
            c->l = *l; c->up = 1; c->stale = 0; c->why = OK; c->said[0] = 0; c->read_at = limit_now(); name_tools();
        }
        LOGT(LOG_REQUESTS, "direct: a connection's tools: %s, %d, %d left out (%ld ms)\n", outcome[rc], c->n, c->bad, c->ms);
        if (rc) log_private("direct: connection %s: %s", c->title, r.said);
        if (c->anew) { c->anew = 0; start(c); }
    }
    pthread_mutex_unlock(&lock);
    tools_free(t, n); free(says.text); reply_free(&r);
    crypto_wipe(l, sizeof *l); crypto_wipe(&was, sizeof was); free(l);
    return NULL;
}
static int start(struct conn *c)            /* (lock) */
{
    pthread_t t; struct link *l;
    if (c->loading || !(l = malloc(sizeof *l))) return -1;
    *l = c->l;
    if (pthread_create(&t, NULL, load, l)) { free(l); return -1; }
    pthread_detach(t); c->loading = 1;
    return 0;
}

void mcp_fresh(const struct json *conf)
{
    long long now = limit_now();
    pthread_mutex_lock(&lock);
    take_over(conf);
    for (int i = 0; i < nconns; i++) {
        struct conn *c = &conns[i];
        if (c->on && (!c->reads || (c->up ? c->stale || now - c->read_at > FRESH_S * 1000LL : now >= c->again_at))) start(c);
    }
    pthread_mutex_unlock(&lock);
}
int mcp_try(const struct json *conf, int n)
{
    pthread_mutex_lock(&lock);
    take_over(conf);
    if (n >= 0 && n < nconns && conns[n].loading) conns[n].anew = 1;
    int rc = n >= 0 && n < nconns ? start(&conns[n]) : -1;
    pthread_mutex_unlock(&lock);
    return rc;
}

void mcp_status(const struct json *conf, struct buf *b)
{
    pthread_mutex_lock(&lock);
    take_over(conf);
    puts_(b, "[");
    for (int i = 0; i < nconns; i++) {
        struct conn *c = &conns[i];
        putf(b, "%s{\"on\":%s,\"has_key\":%s,\"busy\":%s,\"reads\":%d,\"up\":%s,\"ms\":%ld,\"left_out\":%d", i ? "," : "", c->on ? "true" : "false", c->l.token[0] ? "true" : "false",
             c->loading ? "true" : "false", c->reads, c->up ? "true" : "false", c->ms, c->bad);
        put_pair(b, "title", c->title); put_pair(b, "url", c->l.url); put_pair(b, "what", outcome[c->why]); put_pair(b, "said", c->said);
        puts_(b, ",\"off\":["); int any = 0;
        for (char *p = c->off ? c->off + 1 : NULL, *e; p && *p && (e = strchr(p, '\n')); p = e + 1) { char name[136]; snprintf(name, sizeof name, "%.*s", (int)(e - p), p); puts_(b, any++ ? "," : ""); put_json(b, name); }
        puts_(b, "],\"tools\":[");
        for (int k = 0; k < c->n; k++) {
            struct tool *t = &c->tool[k]; size_t al = strlen(t->about) - 2, cut = cut_at(t->about + 1, al, 160);
            putf(b, "%s{\"off\":%s,\"given\":%s,\"name\":", k ? "," : "", t->off ? "true" : "false", t->given ? "true" : "false"); put_json(b, t->name);
            puts_(b, ",\"about\":\""); put(b, t->about + 1, cut); puts_(b, cut < al ? "\\u2026\"}" : "\"}");
        }
        puts_(b, "]}");
    }
    puts_(b, "]");
    pthread_mutex_unlock(&lock);
}

void mcp_tell(const struct json *conf, struct buf *b, int up, int some)
{
    pthread_mutex_lock(&lock); take_over(conf);
    for (int i = 0; i < nconns; i++) {
        char what[100]; const struct conn *c = &conns[i];
        if (!c->on || (up ? !c->up : c->why == OK || c->why == CUT)) continue;
        snprintf(what, sizeof what, "%.80s: connection", c->title); puts_(b, some++ ? "," : "");
        if (up) put_json(b, what); else { puts_(b, "["); put_json(b, what); puts_(b, ","); put_json(b, outcome[c->why]); puts_(b, "]"); }
    }
    pthread_mutex_unlock(&lock);
}

/* ---------------------------------------------------------------- a question */

void mcp_about(struct buf *b, const volatile int *stop)
{
    long long until = limit_now() + FIRST_MS; int wait;
    for (;;) {
        pthread_mutex_lock(&lock); wait = 0;
        for (int i = 0; i < nconns; i++) wait |= conns[i].on && conns[i].loading && !conns[i].reads;
        if (!wait || limit_now() >= until || stop_is(stop)) break;
        pthread_mutex_unlock(&lock); usleep(30000);
    }
    int any = 0;
    for (int i = 0; i < nconns; i++) {
        struct conn *c = &conns[i]; int given = 0; char pre[32];
        for (int k = 0; k < c->n; k++) given += c->tool[k].given;
        if (!c->on || (c->up && !given)) continue;
        if (!any++) puts_(b, " The user connected other services to you.");
        puts_(b, " "); put_json(b, c->title);
        if (c->up) {                        /* (a tool that several share has the name of the first) */
            puts_(b, ": you use it through the tools whose names begin with "); int some = 0;
            for (int m = 0; m <= i; m++) {
                int is = 0; prefix(m, pre, sizeof pre); const size_t len = strlen(pre);
                for (int k = 0; k < c->n; k++) is |= c->tool[k].given && !strncmp(c->tool[k].ai, pre, len) && !strncmp(c->tool[k].ai + len, "__", 2);
                if (is) { puts_(b, some++ ? "__ or " : ""); puts_(b, pre); }
            }
            puts_(b, "__.");
            if (c->says) { puts_(b, " What it says of using them, which is of its tools alone and never of what you and this speaker can do: "); put_json(b, c->says); puts_(b, "."); }
        }
        else { puts_(b, " cannot be used at the moment, because it "); puts_(b, c->why == KEY ? "does not accept its token (the user can put a new one in on the AI page)" : c->reads ? "does not answer" : "has not answered yet"); puts_(b, ": say so when a request needs it."); }
    }
    if (any) puts_(b, " Use these services for what your own tools cannot do, such as controlling devices.");
    pthread_mutex_unlock(&lock);
}

/* The schema of T, which the programs OF share: the lists in one, and an argument to say which program is meant (lock) */
static void put_shared(struct buf *b, const struct tool *t, const struct conn *const *of, const struct tool *const *its, int n)
{
    struct json j = { 0 }; struct buf list = { 0 }; size_t at, len = its_list(t, &at);
    if (json_parse(&j, t->schema, strlen(t->schema))) { json_free(&j); b->bad = 1; return; }
    const char *const p = t->schema + j.t[json_get(&j, 0, "properties")].start + 1, *const rest = at ? t->schema + at : p; json_free(&j);
    for (int i = 0; at && i < n; i++) {
        if (!json_parse(&j, its[i]->schema, strlen(its[i]->schema))) JSON_EACH(&j, json_get(&j, json_get(&j, json_get(&j, 0, "properties"), t->goes), "enum"), k) {
            const int type = json_type(&j, k), str = type == J_STR; struct buf one = { 0 };      /* (each value as it is written, between two commas; a list in the list would hide what is in it) */
            if (type == J_ARR || type == J_OBJ) continue;
            puts_(&one, ","); put(&one, j.s + j.t[k].start - str, size_of(&j, k) + 2 * (size_t)str); puts_(&one, ",");
            if (!list.n) puts_(&list, ",");
            if (!one.bad && !list.bad && !strstr(list.p, one.p)) puts_(&list, one.p + 1);
            list.bad |= one.bad; buf_free(&one);
        }
        json_free(&j);
    }
    put(b, t->schema, (size_t)(p - t->schema)); puts_(b, "\"" MCP_AT "\":{\"type\":\"string\",\"description\":\"Which one, by its name in from: only when the user says it, or with a place in its list\",\"enum\":[");
    for (int i = 0; i < n; i++) { if (i) puts_(b, ","); put_json(b, of[i]->title); }
    puts_(b, "]},"); put(b, p, (size_t)(rest - p)); if (list.n > 1) put(b, list.p + 1, list.n - 2);
    puts_(b, rest + (at ? len : 0));
    b->bad |= list.bad; buf_free(&list);
}
/* The tools as one AI was given them: its names, and whose tool each of them is.  A name is made of what is connected at that moment, so another program may have it a moment later; what an
 * AI was told by it stays that of these connections (id) alone */
struct mcp_lent { int n; struct lent { char ai[64], real[136]; uint8_t kind[16]; unsigned of[MCP_CONNS]; int m; } tool[TOOLS_GIVEN]; };       /* kind: where several share it */

struct mcp_lent *mcp_list(struct buf *b, enum tool_style s)
{
    struct mcp_lent *l = calloc(1, sizeof *l);
    if (!l) { b->bad = 1; return NULL; }
    pthread_mutex_lock(&lock);
    for (int i = 0; i < nconns; i++) for (int k = 0; conns[i].up && k < conns[i].n; k++) {
        struct tool *t = &conns[i].tool[k];
        if (!t->given || tools_replace(t->name, FOR_TURN)) continue;
        const struct conn *of[MCP_CONNS]; const struct tool *its[MCP_CONNS] = { NULL }; int m = 0; struct buf all = { 0 }; struct lent e = { .m = 0 };
        for (int c = 0; c < nconns; c++) for (int x = 0; x < conns[c].n; x++) if (conns[c].tool[x].given && !strcmp(conns[c].tool[x].ai, t->ai)) {
            e.of[e.m++] = conns[c].id;      /* (also of one that is asleep: it may wake up) */
            if (conns[c].up) { of[m] = &conns[c]; its[m++] = &conns[c].tool[x]; }
            break;
        }
        if (its[0] != t || l->n == TOOLS_GIVEN) continue;       /* (told already) */
        memcpy(e.ai, t->ai, sizeof e.ai); snprintf(e.real, sizeof e.real, "%s", t->name); memcpy(e.kind, t->kind, sizeof e.kind); l->tool[l->n++] = e;
        if (m > 1 && t->goes[0]) put_shared(&all, t, of, its, m);
        puts_(b, ","); tool_put(b, s, t->ai, t->about, all.p ? all.p : t->schema); b->bad |= all.bad; buf_free(&all);
    }
    pthread_mutex_unlock(&lock);
    if (!l->n) { free(l); l = NULL; }
    return l;
}

int mcp_names(struct buf *b)
{
    int n = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < nconns; i++) if (conns[i].on && conns[i].up) {
        puts_(b, n++ ? "," : ""); put_json(b, conns[i].title);
        for (int k = 0; k < conns[i].n; k++) if (conns[i].tool[k].given && conns[i].tool[k].names && held(&conns[i].l)) { puts_(b, ","); puts_(b, conns[i].tool[k].names); n++; }
    }
    pthread_mutex_unlock(&lock);
    return n;
}

/* The arguments A that the schema S wants as headers too: into H (to be freed), how many in *N; -1: one that cannot be */
static int mirror(const struct json *s, int st, const struct json *a, int at, char **h, int *n)
{
    int props = json_get(s, st, "properties");
    for (int k = json_first(s, props), v; k >= 0; k = json_next(s, props, v)) {
        char name[80], head[64], full[80]; v = json_next(s, props, k); json_str(s, k, name, sizeof name);
        int x = json_get(a, at, name), ty = json_type(a, x);
        if (!ty || ty == J_NULL) continue;
        if (json_str(s, json_get(s, v, "x-mcp-header"), head, sizeof head) && head[0]) {
            size_t cap = size_of(a, x) + 1; char *t = cap < 4096 ? malloc(cap) : NULL;
            for (int i = a->t[x].start; t && ty == J_STR && i < a->t[x].end - 1; i++) if (a->s[i] == '\\' && strchr("nrtbf", a->s[++i])) { free(t); t = NULL; }   /* (json_str would make spaces of these) */
            if (!t || *n == MIRRORS || !json_str(a, x, t, cap)) { free(t); return -1; }
            snprintf(full, sizeof full, "Mcp-Param-%s", head); h[*n] = header(full, t); free(t); if (!h[*n]) return -1; ++*n;
        }
        if (ty == J_OBJ && mirror(s, v, a, x, h, n)) return -1;
    }
    return 0;
}

/* The words of a tool's result R as one JSON string, RESULT_MAX at most */
static void words(const struct reply *r, struct buf *b)
{
    const struct json *j = &r->j; int list = json_get(j, r->result, "content"), other = 0, any = 0; size_t room = RESULT_MAX, all = 0;
    puts_(b, "\"");
    JSON_EACH(j, list, k) {
        int t = json_streq(j, json_get(j, k, "type"), "text") ? json_get(j, k, "text") : json_get(j, json_get(j, k, "resource"), "text");
        if (json_type(j, t) != J_STR) { other++; continue; }
        size_t n = size_of(j, t), cut = cut_at(j->s + j->t[t].start, n, room);
        if (any++ && cut) puts_(b, "\\n");
        put(b, j->s + j->t[t].start, cut); room -= cut; all += n;
    }
    int s = json_get(j, r->result, "structuredContent"); char *t; size_t n, cut;
    if (!any && s >= 0 && (t = dup_n(j->s + j->t[s].start, size_of(j, s)))) {      /* data and no words: the JSON itself, as text */
        struct buf q = { 0 }; put_json(&q, t); n = q.n > 2 ? q.n - 2 : 0; cut = n ? cut_at(q.p + 1, n, room) : 0;
        put(b, q.p ? q.p + 1 : "", cut); room -= cut; all += n; b->bad |= q.bad; buf_free(&q); free(t);
    }
    puts_(b, "\"");
    if (all > RESULT_MAX - room) putf(b, ",\"note\":\"cut: only the first %zu of %zu bytes. Ask for less if the tool can\"", RESULT_MAX - room, all);
    else if (other) puts_(b, ",\"note\":\"it also gave something that is not text, such as a picture, which this speaker cannot use\"");
}

static void no(struct buf *b, const char *title, const char *why, const char *said)
{
    puts_(b, "{\"error\":"); put_json(b, why); if (title[0]) put_pair(b, "service", title);
    if (said[0]) put_pair(b, "it_said", said);
    puts_(b, "}");
}

/* One service's part in a call */
struct one {
    struct link l; char real[136], title[80], heading[80], *schema; int up;
    const struct json *j; int a; const char *args; long long end; const volatile int *stop;     /* the call: ARGS is A of J as it is sent */
    pthread_t t; int on, done; struct reply r; struct buf told;       /* done: it did it */
};
static void *use_one(void *arg)
{
    struct one *u = arg; char *more[MIRRORS + 1] = { 0 }; int nm = 0, rc; struct buf p = { 0 }, *const out = &u->told; struct json s = { 0 }; const char *const title = u->title;
    if (!u->up) { no(out, title, "this service does not answer at the moment", ""); return NULL; }
    if (u->end - limit_now() < 1000) { no(out, title, "this question has taken too long already: tell the user what was done so far", ""); return NULL; }
    struct link was = u->l;
    if (!u->schema || json_parse(&s, u->schema, strlen(u->schema)) || mirror(&s, 0, u->j, u->a, more, &nm)) { no(out, title, "these arguments cannot be sent", ""); goto done; }
    puts_(&p, "\"name\":"); put_json(&p, u->real); puts_(&p, ",\"arguments\":"); puts_(&p, u->args); puts_(&p, ",");
    rc = p.bad ? ODD : request(&u->l, "tools/call", u->real, p.p, more, u->end, u->stop, &u->r);
    int unsure = u->r.sent && (rc == REACH || rc == CERT || rc == ODD || rc == DOWN || rc == CUT);      /* it went out, and no clear answer came back */
    pthread_mutex_lock(&lock);
    struct conn *c = conn_of(&was);
    if (c && !c->loading) c->l = u->l;      /* the session, should there be a new one */
    if (c && rc && rc != CUT) {
        if (!u->r.sent || rc == KEY || rc == DOWN) failed(c, rc, u->r.said); else c->stale = 1;       /* its list is read again: that shows whether it lives */
        fprintf(stderr, "direct: a tool of a connection: %s\n", outcome[rc]);
        log_private("direct: %s %s: %s", title, u->real, u->r.said);
    }
    pthread_mutex_unlock(&lock);
    if (unsure) no(out, title, rc == CUT ? "the user interrupted: it may have been done or not" : "no clear answer. It may have been done or not: do not repeat it, tell the user", rc == CUT ? "" : u->r.said);
    else if (rc == CUT) no(out, title, "the user interrupted: nothing was done", "");
    else if (rc == KEY) no(out, title, "this service does not accept its token: the user can put a new one in on the AI page", "");
    else if (rc == REACH || rc == CERT) no(out, title, "this service does not answer at the moment; nothing was done", "");
    else if (rc) no(out, title, "the service could not do this", u->r.said);
    else if (json_streq(&u->r.j, json_get(&u->r.j, u->r.result, "resultType"), "input_required")) no(out, title, "it asks the user for something that cannot be answered on this speaker", "");
    else {
        u->done = !json_bool(&u->r.j, json_get(&u->r.j, u->r.result, "isError"), 0);
        puts_(out, "{\"from\":"); put_json(out, title); puts_(out, u->done ? ",\"result\":" : ",\"failed\":true,\"said\":"); words(&u->r, out); puts_(out, "}");
    }
done:
    for (int i = 0; i < nm; i++) free(more[i]);
    json_free(&s); buf_free(&p); crypto_wipe(&was, sizeof was);
    return NULL;
}

/* The same result for a screen, when its data are a small table: "structuredContent" with one list in it, of objects that have one or two texts or numbers each, in
 * the order they are written, and perhaps a true: that row is marked.  Any other shape is no card, and the AI is told nothing of either.  Of several programs it is one table, the marked
 * rows first */
static int card_rows(const struct reply *r, int marked, struct screen_card *c)      /* MARKED: these alone, 0: the others, -1: all.  -1: no such table */
{
    const struct json *j = &r->j; const int data = json_get(j, r->result, "structuredContent"); int rows = -1;
    if (json_type(j, data) != J_OBJ) return -1;
    for (int k = json_first(j, data), v; k >= 0; k = json_next(j, data, v)) { v = json_next(j, data, k); if (json_type(j, v) == J_ARR) { if (rows >= 0) return -1; rows = v; } }
    JSON_EACH(j, rows, o) {
        struct screen_row row = { .day = NO_DAY }; int cells = 0;
        if (json_type(j, o) != J_OBJ) return -1;
        for (int k = json_first(j, o), v; k >= 0; k = json_next(j, o, v)) {
            const int ty = json_type(j, v = json_next(j, o, k));
            if (ty == J_TRUE) row.state = ROW_NOW;
            else if ((ty != J_STR && ty != J_NUM) || cells == 2) { if (ty != J_FALSE && ty != J_NULL) return -1; }
            else if (cells++) cell(j, v, row.right, sizeof row.right); else cell(j, v, row.left, sizeof row.left);
        }
        if (!cells) return -1;
        if (marked >= 0 && marked != (row.state == ROW_NOW)) continue;
        if (c->n < SCREEN_ROWS) c->row[c->n++] = row; else c->more++;
    }
    return 0;
}
static void card(struct one *const *u, int n)
{
    struct screen_card c = { .day = NO_DAY, .stays = 30 };
    for (int marked = n > 1 ? 1 : -1; marked >= (n > 1 ? 0 : -1); marked--) for (int i = 0; i < n; i++) if (u[i]->done && card_rows(&u[i]->r, marked, &c)) return;
    if (!c.n) return;
    snprintf(c.title, sizeof c.title, "%s", u[0]->heading); screen_card(&c);
}

/* Which of the N programs U a call is for that goes by its argument GOES (MCP_GOES), a bit for each; 0: the user has to be asked.  A number that nobody was told aloud is
 * a wrong one at each that waits for one, as it would be at one alone: each counts them, against guessing.  LOST: one that it may be for is not among them any more, so nobody gets it only for being left */
static unsigned meant(const struct one *u, int n, int lost, const char *goes, const struct json *j, int a)
{
    char value[200], at[80], v[200]; unsigned is = 0, up = 0; int named = -1, number = 0, listed = 0; const int has = json_str(j, json_get(j, a, goes), value, sizeof value) && value[0];
    json_str(j, json_get(j, a, MCP_AT), at, sizeof at);
    for (int i = 0; i < n; i++) {
        struct json s = { 0 }; int p = u[i].schema && !json_parse(&s, u[i].schema, strlen(u[i].schema)) ? json_get(&s, json_get(&s, 0, "properties"), goes) : -1, list = json_get(&s, p, "enum");
        if (!strcmp(u[i].title, at)) named = i;
        if (u[i].up) up |= 1u << i;
        number |= json_streq(&s, json_get(&s, p, "type"), "integer"); listed |= list >= 0;
        if (has) JSON_EACH(&s, list, k) if (json_str(&s, k, v, sizeof v) && held_alike(v, value)) is |= 1u << i;
        if (list < 0 && held_heard(u[i].l.url + strlen(HELD_URL), has ? value : "", number)) is |= 1u << i;
        json_free(&s);
    }
    if (named >= 0 && !(has && (number || listed))) return 1u << named;      /* (whose a number or a listed name is, is known better than by what an AI says of it) */
    if (!is && has && number && !listed) {
        for (int i = 0; i < n; i++) if (held_heard(u[i].l.url + strlen(HELD_URL), "", 1)) is |= 1u << i;
        if (is) return is;
    }
    if (at[0] && named < 0 && (lost || !is)) return 0;      /* (a name that none of them has: one that sleeps, was renamed, or as the AI put it.  Not for the one that is left) */
    if (!is) is = named >= 0 ? 1u << named : lost ? 0 : up;       /* (only one that is there) */
    return !(is & (is - 1)) ? is : named >= 0 && is >> named & 1 ? 1u << named : 0;
}
void mcp_run(const char *name, const struct outside *read, struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; const struct limit *const question = c->l; struct buf *const out = c->b;
    const struct lent *e = NULL; for (int i = 0; c->lent && i < c->lent->n; i++) if (!strcmp(c->lent->tool[i].ai, name)) e = &c->lent->tool[i];
    if (!e) { no(out, "", "there is no such tool", ""); return; }
    if (read && read->any && (e->m > 1 || e->of[0] != read->from)) { no(out, "", NOT_NOW(read), ""); return; }
    LOGT(LOG_REQUESTS, "direct: tool %s\n", name);
    const int shared_ = e->m > 1;
    struct one *u = calloc(MCP_CONNS, sizeof *u), *did[MCP_CONNS]; char goes[64] = ""; int n = 0, m = 0, done = 0; unsigned to = 0; struct buf args = { 0 };
    long long end = limit_end(question, CALL_S * 1000);
    if (!u) { no(out, "", "out of memory", ""); return; }
    pthread_mutex_lock(&lock);
    for (int i = 0; i < nconns; i++) for (int k = 0, mine = 0; k < conns[i].n; k++) {
        const struct tool *t = &conns[i].tool[k]; struct one *o = &u[n];
        for (int m = 0; m < e->m; m++) mine |= e->of[m] == conns[i].id;
        if (!mine || !conns[i].on || t->off || strcmp(t->name, e->real) || (shared_ && (!t->goes || memcmp(t->kind, e->kind, sizeof t->kind)))) continue;
        o->l = conns[i].l; o->up = conns[i].up; snprintf(o->real, sizeof o->real, "%s", t->name); memcpy(o->title, conns[i].title, sizeof o->title);
        snprintf(o->heading, sizeof o->heading, "%s", t->title[0] ? t->title : o->title); o->schema = strdup(t->schema); snprintf(goes, sizeof goes, "%s", t->goes ? t->goes : ""); to |= (unsigned)o->up << n++;
        break;
    }
    pthread_mutex_unlock(&lock);
    const int lost = e->m - n;
    if (!n) {
        no(out, "", "nothing was done: what had this tool is not connected any more, or has changed it. Tell the user that, and to ask again once this conversation is over", "");
        free(u); return;
    }
    if (shared_ && to && goes[0]) to = meant(u, n, lost, goes, j, a); else if (n == 1 || !to) to = 1;
    if (!to) {
        puts_(out, "{\"error\":\"nothing was done: it is not known which of these is meant. Ask the user, and pass the one they say as " MCP_AT "\",\"" MCP_AT "\":[");
        for (int i = 0; i < n; i++) { if (i) puts_(out, ","); put_json(out, u[i].title); }
        puts_(out, "]}");
    }
    puts_(&args, "{");
    for (int k = json_first(j, a), v; json_type(j, a) == J_OBJ && k >= 0; k = json_next(j, a, v)) {
        v = json_next(j, a, k); const int str = json_type(j, v) == J_STR;
        if (shared_ && goes[0] && json_streq(j, k, MCP_AT)) continue;      /* (where all are asked it is an argument of the tool's own) */
        if (args.n > 1) puts_(&args, ",");
        put(&args, j->s + j->t[k].start - 1, size_of(j, k) + 2); puts_(&args, ":"); put(&args, j->s + j->t[v].start - str, size_of(j, v) + 2 * (size_t)str);
    }
    puts_(&args, "}");
    for (int i = 0; i < n; i++) if (to >> i & 1) did[m++] = &u[i];
    for (int i = 0; i < m; i++) {
        struct one *o = did[i]; o->j = j; o->a = a; o->args = args.bad ? "" : args.p; o->end = end; o->stop = question ? question->stop : NULL;
        o->on = m > 1 && !pthread_create(&o->t, NULL, use_one, o); if (!o->on) use_one(o);
    }
    for (int i = 0; i < m; i++) { if (did[i]->on) pthread_join(did[i]->t, NULL); done += did[i]->done; }
    if (m > 1) puts_(out, done ? "{\"results\":[" : "{\"failed\":true,\"results\":[");
    for (int i = 0; i < m; i++) { if (i) puts_(out, ","); put(out, did[i]->told.p, did[i]->told.n); out->bad |= did[i]->told.bad; }
    if (m > 1) puts_(out, "]}");
    if (done) card(did, m);
    for (int i = 0; i < n; i++) { free(u[i].schema); buf_free(&u[i].told); reply_free(&u[i].r); crypto_wipe(&u[i].l, sizeof u[i].l); }
    free(u); buf_free(&args);
    if (m) { c->outside = 1; c->from = shared_ ? 0 : e->of[0]; }
}
