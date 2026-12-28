#include "direct_wire.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_limit.h"
#include "http.h"
#include "logread.h"
#include "net.h"
#include "../third_party/monocypher.h"

#define ANSWER_MAX (1024 * 1024)

int fault_is(struct fault *f, int status, const char *said) { f->status = status; snprintf(f->said, sizeof f->said, "%s", said); return -1; }

/* Connections that stand open for the next request of the same question: getting one, with its handshake, takes longer than all that the Echo does
 * itself.  Over TLS only: a server at home is reached at once, and a small one may have a single place, which would stay taken */
static pthread_mutex_t line_lock = PTHREAD_MUTEX_INITIALIZER;       /* a leaf */
static struct http_line *lines[3];          /* the newest first */
static unsigned rests;                      /* wire_rest()'s calls: one that was taken, or begun, before the last of them does not come back */
static int kept_for(const char *url) { return !strncmp(url, "https://", 8); }
static struct http_line *line_take(const char *url, unsigned *since)
{
    struct http_line *l = NULL; const size_t n = sizeof lines / sizeof *lines;
    pthread_mutex_lock(&line_lock); *since = rests;
    for (size_t i = 0; i < n && !l; i++) if (lines[i] && http_line_to(lines[i], url)) {
        l = lines[i]; memmove(lines + i, lines + i + 1, (n - 1 - i) * sizeof *lines); lines[n - 1] = NULL;
    }
    pthread_mutex_unlock(&line_lock);
    return l;
}
static void line_keep(struct http_line *l, unsigned since)
{
    if (!l) return;
    const size_t n = sizeof lines / sizeof *lines;
    pthread_mutex_lock(&line_lock);
    struct http_line *old = l;
    if (since == rests) { old = lines[n - 1]; memmove(lines + 1, lines, (n - 1) * sizeof *lines); lines[0] = l; }
    pthread_mutex_unlock(&line_lock);
    http_line_drop(old);
}
void wire_ready(const char *base, const volatile int *stop)
{
    char err[200]; unsigned since = 0; struct http_line *l = kept_for(base) ? line_take(base, &since) : NULL;
    if (kept_for(base) && !l) http_dial(&(struct http){ .url = base, .verify = 1, .connect_s = 2, .total_s = 2, .stop = stop, .race = 1, .line = &l }, err, sizeof err);
    line_keep(l, since);
}
void wire_rest(void)
{
    struct http_line *l[sizeof lines / sizeof *lines];
    pthread_mutex_lock(&line_lock); memcpy(l, lines, sizeof l); memset(lines, 0, sizeof lines); rests++; pthread_mutex_unlock(&line_lock);
    for (size_t i = 0; i < sizeof l / sizeof *l; i++) http_line_drop(l[i]);
}
/* Why a request took far longer than the same one does otherwise (three times as long, and by a second), as far as can be known from here.  WHAT: its
 * path, which names nobody.  MS: until its answer began, or nothing came of it */
static void said_slow(const char *what, const struct http *r, long ms)
{
    static struct { char url[160]; long ms; } usual[8]; static int at;     /* line_lock */
    char url[160], was[40] = "", conn[60] = "", again[60] = ""; int i = 0; long u;
    snprintf(url, sizeof url, "%s", r->url);
    pthread_mutex_lock(&line_lock);
    while (i < 8 && strcmp(usual[i].url, url)) i++;
    if (i == 8) { i = at++ % 8; memcpy(usual[i].url, url, sizeof url); usual[i].ms = 0; }
    u = usual[i].ms;
    if (r->how.first_ms) usual[i].ms = !u ? ms : (3 * u + (ms < 3 * u ? ms : 3 * u)) / 4;
    pthread_mutex_unlock(&line_lock);
    if (!r->how.company && !(u ? ms > 3 * u && ms > u + 1000 : ms > 4000)) return;
    if (u) snprintf(was, sizeof was, " (usually %ld)", u);
    if (r->how.connect_ms) snprintf(conn, sizeof conn, ", %ld ms of it for a connection", r->how.connect_ms);
    if (r->how.company) snprintf(again, sizeof again, ", %d more opened beside it, asked again %d times", r->how.company, r->how.again);
    fprintf(stderr, "direct: slow: %.*s: %s after %ld ms%s: over a %s connection%s%s, %u packets sent again, round trip %ld ms\n", (int)strcspn(what, "?"), what,
            r->how.first_ms ? "an answer" : "none", ms, was, r->how.kept ? "kept" : "new", conn, again, r->how.resent, r->how.rtt_ms);
}
/* R, over a line that is there, which stays for the next.  The one place where direct mode asks a service anything over HTTP.
 * WHAT: for said_slow, NULL: nobody waits for it */
static int run(const char *what, struct http *r, char *err, size_t cap)
{
    struct http_line *l = NULL; unsigned since = 0; const long long began = limit_now();
    if (kept_for(r->url)) { l = line_take(r->url, &since); r->line = &l; }
    r->race = 1;
    int rc = http_run(r, err, cap);
    line_keep(l, since);
    if (what) said_slow(what, r, r->how.first_ms ? r->how.first_ms : (long)(limit_now() - began));
    return rc;
}

/* an answer on its way: its body to DATA only when it is one, an error's kept */
struct answer { int status; struct buf *out; const struct post *p; };
static int answer_head(void *arg, int status, long long length) { (void)length; ((struct answer *)arg)->status = status; return 0; }
static int answer_data(void *arg, const void *d, size_t n)
{
    struct answer *a = arg;
    if (a->p->data && a->status >= 200 && a->status < 300) return a->p->data(a->p->arg, d, n);
    if (a->out->n + n > ANSWER_MAX) return 1;
    put(a->out, d, n);
    return a->out->bad;
}
#define UP_LEAST 16000                      /* bytes: what is larger is a recording, or a long conversation */
__thread long wire_up_ms;
int wire_post(const struct post *p, const struct buf *body, struct buf *out, struct fault *f)
{
    char url[600], auth[600], err[200] = ""; const char *hdr[6]; int h = 0; struct answer a = { 0, out, p };
    memset(f, 0, sizeof *f);
    if (body && body->bad) return fault_is(f, 400, "out of memory");
    if ((size_t)snprintf(url, sizeof url, "%s%s", p->base, p->path) >= sizeof url) return fault_is(f, 400, "its address is too long");
    if (p->key[0]) {
        if ((size_t)snprintf(auth, sizeof auth, p->auth, p->key) >= sizeof auth) return fault_is(f, 401, "the key is too long");
        hdr[h++] = auth;
    }
    for (const char *const *x = p->headers; *x && h < 5; x++) hdr[h++] = *x;
    hdr[h] = NULL;
    struct http r = { .url = url, .headers = hdr, .body = body ? body->p : NULL, .body_len = body ? body->n : 0, .agent = "hassmic", .verify = 1,
                      .connect_s = p->connect_s, .total_s = p->total_s, .low_s = p->low_s, .low_bytes = p->low_s ? 1 : 0, .stop = p->stop, .head = answer_head, .data = answer_data, .arg = &a };
    int rc = run(p->path, &r, err, sizeof err);
    crypto_wipe(auth, sizeof auth);
    wire_up_ms = r.how.up_ms;
    if (r.how.up_ms && r.body_len >= UP_LEAST) LOGT(LOG_REQUESTS, "direct: %.*s: the upload of %zu kB took %ld ms (round trip %ld ms); the answer began %ld ms after the request, %ld of them for a connection\n",
                                                    (int)strcspn(p->path, "?"), p->path, r.body_len / 1000, r.how.up_ms, r.how.rtt_ms, r.how.first_ms, r.how.connect_ms);
    if (rc == HTTP_OK && r.status >= 200 && r.status < 300) return 0;
    if (rc == HTTP_CANCELLED || rc == HTTP_ENDED) return fault_is(f, FAULT_CUT, "");
    if (rc) return fault_is(f, 0, err);
    if (out->p) mask_key(out->p, out->n, p->key);
    return fault_is(f, r.status, out->p ? out->p : "");
}

int wire_there(const char *url, const volatile int *stop, struct fault *f)
{
    char err[256] = "";
    const int rc = run(NULL, &(struct http){ .url = url, .agent = "hassmic", .verify = 1, .connect_s = 1, .total_s = 2, .stop = stop }, err, sizeof err);
    if (rc != HTTP_OK) fault_is(f, rc == HTTP_CANCELLED ? FAULT_CUT : 0, err);
    return rc == HTTP_OK;
}

/* HOST, PORT and the rest of the address of an http or https URL: 1 for https, 0, or -1 */
static int parts_of(const char *url, char *host, size_t cap, int *port, const char **path)
{
    int tls = !strncmp(url, "https://", 8), v6; const char *h = url + (tls ? 8 : 7), *e;
    if (!tls && strncmp(url, "http://", 7)) return -1;
    if ((v6 = *h == '[')) h++;
    size_t n = strcspn(h, v6 ? "]" : ":/");
    if (!n || n >= cap) return -1;
    memcpy(host, h, n); host[n] = 0; e = h + n + v6;
    *port = *e == ':' ? atoi(e + 1) : tls ? 443 : 80;
    *path = e + strcspn(e, "/");
    return tls;
}
int wire_dial(struct ws *w, const struct dial *d, struct fault *f)
{
    char host[256], auth[600]; const char *base, *const headers[] = { auth, "User-Agent: hassmic", NULL }; struct buf path = { 0 }; int port, status, rc = 0, fd; struct http_line *l = NULL; struct tls *t = NULL;
    int tls = parts_of(d->base, host, sizeof host, &port, &base);
    if (tls < 0) return fault_is(f, 400, "its address is no http or https address");
    if ((size_t)snprintf(auth, sizeof auth, d->auth, d->key) >= sizeof auth) return fault_is(f, 401, "the key is too long");
    d->address(&path, base, d->model);
    if (path.bad) rc = fault_is(f, 503, "no memory");
    else if (http_dial(&(struct http){ .url = d->base, .verify = 1, .connect_s = 8, .stop = d->stop, .race = 1, .line = &l }, f->said, sizeof f->said)) { f->status = 0; rc = -1; }
    else { fd = http_line_open(l, &t); rc = ws_dial(w, &(struct ws_dial){ .host = host, .port = port, .tls = tls, .path = path.p, .headers = headers, .stop = d->stop, .fd = &fd, .t = t }, &status, f->said, sizeof f->said); if (rc) f->status = status; }
    crypto_wipe(auth, sizeof auth); buf_free(&path);
    return rc;
}
/* A reason without a space is a code ("invalid_request_error.invalid_api_key") */
void wire_closed(const struct ws *w, struct fault *f)
{
    const char *why = w->why, *dot = strrchr(why, '.');
    static const struct { int code, status; } as[] = { { 1002, 400 }, { 1003, 400 }, { 1007, 400 }, { 1008, 400 }, { 1009, 400 }, { 1011, 500 }, { 1012, 503 }, { 1013, 503 } };
    f->status = w->code >= 3000 ? 400 : 0;
    for (size_t i = 0; i < sizeof as / sizeof *as; i++) if (as[i].code == w->code) f->status = as[i].status;
    snprintf(f->said, sizeof f->said, "%s", why[0] ? why : "the connection was closed");
    if (!strchr(why, ' ')) snprintf(f->code, sizeof f->code, "%.63s", dot ? dot + 1 : why);
}

static char *string(const struct json *j, int t, int (*read)(const struct json *, int, char *, size_t))
{
    if (json_type(j, t) != J_STR) return NULL;
    size_t cap = (size_t)(j->t[t].end - j->t[t].start) + 1; char *d = malloc(cap);
    if (d) read(j, t, d, cap);
    return d;
}
char *wire_string(const struct json *j, int t) { return string(j, t, json_str); }
char *wire_lines(const struct json *j, int t) { return string(j, t, json_lines); }

static size_t raw_at(const struct json *j, int t, const char **s)
{
    if (t < 0) { *s = "null"; return 4; }
    int str = json_type(j, t) == J_STR;     /* its quotes */
    *s = j->s + j->t[t].start - str;
    return (size_t)(j->t[t].end - j->t[t].start) + 2 * (size_t)str;
}
void wire_raw(struct buf *b, const struct json *j, int t) { const char *s; size_t n = raw_at(j, t, &s); put(b, s, n); }
char *wire_text(const struct json *j, int t)
{
    const char *s; size_t n = raw_at(j, t, &s); char *d = malloc(n + 1);
    if (d) { memcpy(d, s, n); d[n] = 0; }
    return d;
}

void openai_address(struct buf *path, const char *base, const char *model)
{
    size_t n = strlen(base); while (n && base[n - 1] == '/') n--;
    put(path, base, n); puts_(path, "/realtime?model=");
    for (; *model; model++) if (isalnum((unsigned char)*model) || strchr("-._", *model)) put(path, model, 1); else putf(path, "%%%02X", (unsigned char)*model);
}
/* as an HTTP error would have it */
void openai_fault(const struct json *j, int err, struct fault *f)
{
    char type[64], param[64]; json_str(j, json_get(j, err, "param"), param, sizeof param);
    json_str(j, json_get(j, err, "type"), type, sizeof type); json_str(j, json_get(j, err, "code"), f->code, sizeof f->code); json_str(j, json_get(j, err, "message"), f->said, sizeof f->said);
    f->status = !strcmp(f->code, "invalid_api_key") ? 401 : !strcmp(type, "insufficient_quota") ? 402 : strstr(f->code, "rate_limit") ? 429 : strstr(type, "server") ? 500 : strstr(f->code, "model") || !strcmp(param, "model") ? 404 : 400;
}

/* a server in this home: a private address (net.h), or a name only the home network knows */
int direct_home_url(const char *u)
{
    char host[256];
    const char *h = strstr(u, "://"); if (!h) return 0;
    h += 3; int v6 = *h == '['; h += v6;
    size_t l = strcspn(h, v6 ? "]" : ":/?#"); if (l >= sizeof host) return 0;
    memcpy(host, h, l); host[l] = 0;
    return net_home_name(host);
}

void tool_put(struct buf *b, enum tool_style s, const char *name, const char *about, const char *params)
{
    static const struct { const char *open, *params, *close; } as[] = {
        [TOOLS_CHAT] = { "{\"type\":\"function\",\"function\":{\"name\":", ",\"parameters\":", "}}" },
        [TOOLS_CLAUDE] = { "{\"name\":", ",\"input_schema\":", "}" },
        [TOOLS_OPENAI] = { "{\"type\":\"function\",\"name\":", ",\"parameters\":", "}" },
        /* (its "parameters" takes less than JSON Schema has.  BLOCKING: it waits for the answer before it speaks of it) */
        [TOOLS_GEMINI] = { "{\"behavior\":\"BLOCKING\",\"name\":", ",\"parametersJsonSchema\":", "}" },
        [TOOLS_MCP] = { "{\"name\":", ",\"inputSchema\":", "}" } };
    puts_(b, as[s].open); put_json(b, name); puts_(b, ",\"description\":"); puts_(b, about);
    puts_(b, as[s].params); puts_(b, params); puts_(b, as[s].close);
}
void base_without(const char *at, const char *cut, char out[256]) { size_t n = strlen(at), c = strlen(cut); snprintf(out, 256, "%.*s", (int)(n >= c && !strcmp(at + n - c, cut) ? n - c : n), at); }
