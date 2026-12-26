/* Direct mode (-P direct): the Echo answers by itself, with no Home Assistant and no PC.  A request's audio goes to a
 * speech-to-text service, the words to the AI their first word names ("smart ..."), its answer to a
 * text-to-speech service, and the speech to the speaker.  Everything about it is in state/direct.json, which the
 * settings page writes (direct_save, web.c /api/direct) and which is read anew for each request (docs/direct.md).
 *
 * Threads: main.c calls start, audio, end, stop and cancel with core_lock held, so none of them may wait for a server.
 * They leave a job for the one worker thread here, which holds the lock only to look at or change the run.  `gen`
 * counts runs: a worker whose run was given up meanwhile finds another number and drops what it has. */
#include <errno.h>
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "clock.h"
#include "core.h"
#include "direct.h"
#include "direct_buf.h"
#include "direct_mcp.h"
#include "direct_radio.h"
#include "direct_sense.h"
#include "direct_tools.h"
#include "http.h"
#include "json.h"
#include "live.h"
#include "logread.h"
#include "plugin.h"
#include "screen.h"
#include "sendspin.h"
#include "sntp.h"
#include "statefile.h"
#include "../third_party/monocypher.h"

#define RATE 16000
#define TTS_RATE 24000                      /* what OpenAI's "pcm" speech format is: 16 bit, mono */
#define REQUEST_S 15                        /* the longest request */
#define SILENCE_S 6                         /* nobody spoken by then: the turn ends, and nothing is uploaded */
#define HEARD_MIN 30                        /* 10 ms frames of the talker that make a request (as micend.c's) */
#define ANSWER_MAX (1024 * 1024)
#define SAY_MAX 3000                        /* bytes of an answer that are spoken */
#define TURNS 6                             /* earlier questions and answers sent along */
#define FORGET_S 300
#define QUESTION_S 180                      /* the longest a question takes, from the end of its words to its answer's: a slow computer at home may need minutes */
#define CLOUD_S 30                          /* the longest a cloud service has for one request, or a service that another one stands in for */
#define SPEECH_S 64                         /* the longest a voice at home stays silent (http.h's longest LOW_S) */
#define ASKS 5                              /* questions of the AI that open the microphone in a row, without a wake word between: a TV answers them all */
#define ROUNDS 6                            /* times an AI may use its tools for one question */
#define DOWN_S 60                           /* a speech service that failed is not asked first again for so long */

/* ---------------------------------------------------------------- the run (core_lock held) */

enum { JOB_NONE, JOB_ANSWER, JOB_SILENCE };
static pthread_cond_t wake_worker = PTHREAD_COND_INITIALIZER;
static int job;
static unsigned gen;
static volatile int stop_run;               /* the worker's request under way ends within 250 ms (http.h) */
static int16_t *mic; static size_t mic_n;   /* the request so far, REQUEST_S at most */
static int mic_open;
static char live_word[64];                  /* the wake word that leads straight into a live conversation, "" none (wake_apply) */
static int by_word;                         /* it began this run */
static int follows;                         /* this run is the answer to a question of the AI's: how many in a row, 0 no */

static void drop(void) { gen++; job = JOB_NONE; mic_open = 0; stop_run = 1; live_cancel(); }
static void submit(int what) { mic_open = 0; job = what; pthread_cond_signal(&wake_worker); }

static void start(void)
{
    drop(); live_stop("a new request");
    mic_n = 0; mic_open = 1;
    follows = core_run_source() == PLUGIN_REQ_FOLLOW_UP ? follows + 1 : 0;
    by_word = !follows && live_word[0] && !strcmp(core_wake_id(), live_word);
}
static void audio(const void *pcm, size_t len)
{
    size_t n = len / 2, room = (size_t)REQUEST_S * RATE - mic_n;
    if (!mic_open || !mic) return;
    if (n > room) n = room;
    memcpy(mic + mic_n, pcm, n * 2); mic_n += n;
    if (by_word && mic_n >= RATE * 3 / 2 && core_talker_heard() < 5) { mic_n = 0; submit(JOB_ANSWER); }     /* that word alone: a conversation, and nothing said yet */
    else if (mic_n >= (size_t)SILENCE_S * RATE && core_talker_heard() < HEARD_MIN) submit(JOB_SILENCE);
    else if (mic_n >= (size_t)REQUEST_S * RATE) submit(JOB_ANSWER);
}
static void end(void) { if (mic_open) submit(JOB_ANSWER); }

/* ---------------------------------------------------------------- state/direct.json */

/* As read last by this thread: the worker's, or a request's to the settings page or its test, which free it (conf_free) */
static __thread struct json conf; static __thread char *conf_text;

static void state_path(char *out, size_t cap, const char *file)
{
    const char *d = getenv("HASSMIC_STATE");
    snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", file);
}
static void conf_free(void) { json_free(&conf); memset(&conf, 0, sizeof conf); free(conf_text); conf_text = NULL; }
static int conf_load(void)
{
    char p[300]; long n;
    state_path(p, sizeof p, "direct.json");
    conf_free();
    FILE *f = fopen(p, "rb");
    if (!f) { fprintf(stderr, "direct: no %s: %s\n", p, strerror(errno)); return -1; }
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n < 65536 && !fseek(f, 0, SEEK_SET) && (conf_text = malloc((size_t)n + 1))) {
        size_t got = fread(conf_text, 1, (size_t)n, f); conf_text[got] = 0;
        if (!json_parse(&conf, conf_text, got) && json_type(&conf, 0) == J_OBJ) { fclose(f); return 0; }
    }
    fclose(f);
    fprintf(stderr, "direct: %s is not valid JSON\n", p);
    return -1;
}
/* OBJ's KEY, or DEF where it has none */
static const char *field(const struct json *j, int obj, const char *key, const char *def, char *out, size_t cap)
{
    if (obj < 0 || !json_str(j, json_get(j, obj, key), out, cap) || !out[0]) snprintf(out, cap, "%s", def);
    return out;
}
static const char *conf_str(int obj, const char *key, const char *def, char *out, size_t cap) { return field(&conf, obj, key, def, out, cap); }

#define OPENAI "https://api.openai.com/v1"
#define ANTHROPIC "https://api.anthropic.com/v1"
#define HEAR_MODEL "gpt-4o-mini-transcribe" /* where the settings name none */
#define SAY_MODEL "gpt-4o-mini-tts"
#define SAY_VOICE "alloy"
/* where OBJ's requests go, without the slash at its end */
static const char *service_url(const struct json *j, int obj, char *out, size_t cap)
{
    field(j, obj, "url", json_streq(j, json_get(j, obj, "api"), "anthropic") ? ANTHROPIC : OPENAI, out, cap);
    for (size_t l = strlen(out); l && out[l - 1] == '/'; ) out[--l] = 0;
    return out;
}

/* All that the settings ask a service for: AS "ai", "live", "listen" or "speak", O the entry that says where and how.  Listening
 * and speaking are always among them: without an entry (O -1) they go to OpenAI */
#define ROUTES_MAX 12
#define KEY_MAX 400
#define USES (2 * ROUTES_MAX + 4)
struct use { const char *as; int o; };
static int uses(const struct json *j, struct use *u)
{
    static const char *const part[] = { "listen", "speak" }; int n = 0;
    JSON_EACH(j, json_get(j, 0, "routes"), r) if (n < 2 * ROUTES_MAX) {
        u[n++] = (struct use){ "ai", r };
        if (json_get(j, r, "live") >= 0) u[n++] = (struct use){ "live", r };
    }
    for (int i = 0; i < 2; i++) {
        int o = json_get(j, 0, part[i]), second = json_get(j, o, "backup");
        u[n++] = (struct use){ part[i], o };
        if (second >= 0) u[n++] = (struct use){ part[i], second };
    }
    return n;
}

/* A key belongs to a service, which is its address: all that goes there uses it, and it goes nowhere else.  J has them in
 * "keys".  An entry may have one of its own instead (a second account): that key has a label in "keys", "own", and the
 * entry names it, wherever in the list it is.
 * Until 2026-12-26 each entry had its key in itself: the first one for an address is the service's then, another its
 * entry's own, whose label is its place among the uses of that file.  An entry that a save sends has a key just typed */
static int take(const struct json *j, int obj, const char *key, int plain, char *out, size_t cap);
static int key_for(const struct json *j, int obj, const char *url, char *out, size_t cap)
{
    char at[256];
    if (!strcmp(service_url(j, obj, at, sizeof at), url) && !take(j, obj, "key", 1, out, cap) && out[0]) return 1;
    out[0] = 0;
    return 0;
}
static int key_at(const struct json *j, const char *url, char *out, size_t cap)        /* the service's.  1, or 0 and "" */
{
    struct use u[USES]; int n = uses(j, u);
    JSON_EACH(j, json_get(j, 0, "keys"), k) if (json_get(j, k, "own") < 0 && key_for(j, k, url, out, cap)) return 1;
    for (int i = 0; i < n; i++) if (json_get(j, u[i].o, "own") < 0 && key_for(j, u[i].o, url, out, cap)) return 1;
    out[0] = 0;
    return 0;
}
static int own_key(const char *label, const char *url, char *out, size_t cap)          /* a saved one.  As key_at */
{
    struct use u[USES]; int n = uses(&conf, u), i = atoi(label);
    JSON_EACH(&conf, json_get(&conf, 0, "keys"), k) if (json_streq(&conf, json_get(&conf, k, "own"), label)) return key_for(&conf, k, url, out, cap);
    out[0] = 0;
    return json_get(&conf, 0, "keys") < 0 && i >= 0 && i < n && key_for(&conf, u[i].o, url, out, cap);
}
static const char *own_label(int o, char *out, size_t cap)     /* of O's own key, "" where it uses the service's */
{
    char url[256], key[KEY_MAX], all[KEY_MAX]; struct use u[USES]; int n = uses(&conf, u), i = 0;
    if (conf_str(o, "own", "", out, cap)[0] || !key_for(&conf, o, service_url(&conf, o, url, sizeof url), key, sizeof key)) return out;
    key_at(&conf, url, all, sizeof all);
    if (strcmp(key, all)) { while (i < n && u[i].o != o) i++; snprintf(out, cap, "%d", i); }
    crypto_wipe(key, sizeof key); crypto_wipe(all, sizeof all);
    return out;
}
static const char *service_key(int o, char *out, size_t cap)
{
    char url[256], own[20]; service_url(&conf, o, url, sizeof url);
    if (own_label(o, own, sizeof own)[0]) own_key(own, url, out, cap); else key_at(&conf, url, out, cap);
    return out;
}

/* ---------------------------------------------------------------- which AI: the request's first word */

static int word_char(unsigned char c) { return isalnum(c) || c >= 0x80 || c == '\''; }
static const char *skip(const char *s) { while (*s && !word_char((unsigned char)*s)) s++; return s; }
/* TEXT after the words of NAME it begins with (case and punctuation aside), or NULL */
static const char *after(const char *text, const char *name)
{
    text = skip(text); name = skip(name);
    if (!*name) return NULL;
    while (*name) {
        while (word_char((unsigned char)*name)) if (tolower((unsigned char)*name++) != tolower((unsigned char)*text++)) return NULL;
        if (word_char((unsigned char)*text)) return NULL;       /* "smart" is not "smartphone" */
        name = skip(name); text = skip(text);
    }
    return text;
}
/* The route TEXT names (its token in "routes"), else USUAL; *REST is what is left to ask.  "Alexa", "hey" and "ask"
 * before the name are passed over.  A name with nothing after it is the question itself */
static int route_of(const char *text, int usual, const char **rest)
{
    static const char *const lead[] = { "alexa", "hey", "ask" };
    const char *t = text; int routes = json_get(&conf, 0, "routes");
    for (size_t i = 0; i < sizeof lead / sizeof *lead; i++) { const char *a = after(t, lead[i]); if (a && *a) t = a; }
    JSON_EACH(&conf, routes, r)
        JSON_EACH(&conf, json_get(&conf, r, "names"), k) {
            char name[64]; const char *a;
            if (json_str(&conf, k, name, sizeof name) && (a = after(t, name))) { *rest = *a ? a : text; return r; }
        }
    *rest = text;
    return usual;
}

/* ---------------------------------------------------------------- asking a server */

static int keep(void *arg, const void *d, size_t n)
{
    struct buf *b = arg;
    if (b->n + n > ANSWER_MAX) return 1;
    put(b, d, n);
    return b->bad;
}

/* Why a service gave no answer, for the one who asked: said aloud, and shown on the settings page */
enum trouble { T_NONE, T_CUT, T_REACH, T_CLOCK, T_KEY, T_CREDIT, T_BUSY, T_MODEL, T_DOWN, T_SLOW, T_REFUSED, T_ODD, T_HERE, T_KINDS };
static const struct { const char *id, *say; } troubles[T_KINDS] = {
    [T_NONE] = { "none", "" }, [T_CUT] = { "cut", "" },
    [T_REACH] = { "unreachable", "Sorry, I can't reach %s right now." },
    [T_CLOCK] = { "clock", "I don't know what time it is yet, and without it I can't connect safely. Please try again in a minute." },
    [T_KEY] = { "key", "%s doesn't accept its key. Please check it on my settings page." },
    [T_CREDIT] = { "credit", "%s has no credit left, or has reached its spending limit. Please check its billing page." },
    [T_BUSY] = { "busy", "%s is getting too many requests. Please try again in a minute." },
    [T_MODEL] = { "model", "%s doesn't know the model I ask it for. Please check it on my settings page." },
    [T_DOWN] = { "down", "%s is having trouble right now. Please try again later." },
    [T_SLOW] = { "slow", "%s took too long to answer. Please try again." },
    [T_REFUSED] = { "refused", "%s didn't take that request. My settings page says why." },
    [T_ODD] = { "odd", "I didn't understand the answer from %s." },
    [T_HERE] = { "occupied", "Sorry, not now: %s." },            /* (nothing of the service's: `said` is why) */
};

static __thread long long question_end;    /* the worker's question must be answered by then (limit_now's clock); 0: none runs, a request has its own time */
static int patience(int s)                  /* S seconds in ms; HASSMIC_DIRECT_PATIENCE: so many percent of it (tests) */
{
    const char *e = getenv("HASSMIC_DIRECT_PATIENCE"); int p = e ? atoi(e) : 0;
    return s * 10 * (p > 0 ? p : 100);
}

/* the last one, until something works again */
static pthread_mutex_t note_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { enum trouble what; char who[80], said[240]; time_t at; } note;
static time_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

static __thread char said[240];             /* what the service itself said of this thread's last failure */
static __thread const volatile int *stopper = &stop_run;       /* ends this thread's request (a test has none) */

static __thread int hurry;                  /* another service stands by: this one gets two seconds to pick up */

static void noted(enum trouble what, const char *who)
{
    if (what == T_CUT) return;
    pthread_mutex_lock(&note_lock);
    note.what = what; note.at = mono(); snprintf(note.who, sizeof note.who, "%s", who); snprintf(note.said, sizeof note.said, "%s", said);
    pthread_mutex_unlock(&note_lock);
}

/* ERR, http.c's or ws.c's, ended a request without an answer.  No certificate is valid by a clock that nobody has set */
static enum trouble unanswered(const char *err) { return http_cert_refused(err) && !clock_synced() ? T_CLOCK : http_too_slow(err) ? T_SLOW : T_REACH; }

/* STATUS and the body of an error.  The services put different things under one status: OpenAI's 429 is too many
 * requests or no credit (insufficient_quota), Anthropic says 400 for no credit and for a spending limit, Gemini 400 for
 * a wrong key and 429 for a used up quota */
static enum trouble trouble_from(int status, const char *code)
{
    if (status == 402 || !strcmp(code, "insufficient_quota") || !strcmp(code, "billing_hard_limit_reached") || strcasestr(said, "credit balance") ||
        strcasestr(said, "usage limits") || strcasestr(said, "exceeded your current quota") || (status == 429 && strcasestr(said, "billing"))) return T_CREDIT;
    if (status == 401 || status == 403 || !strcmp(code, "invalid_api_key") || strcasestr(said, "api key not valid") || strcasestr(said, "invalid api key")) return T_KEY;
    if (status == 429 || strstr(code, "rate_limit")) return T_BUSY;
    if (status == 404 || !strcmp(code, "model_not_found")) return T_MODEL;
    return status >= 500 ? T_DOWN : T_REFUSED;
}
static enum trouble trouble_of(int status, const struct buf *b)
{
    struct json j = { 0 }; char code[64] = ""; said[0] = 0;
    if (b->p && !json_parse(&j, b->p, b->n)) {
        int o = json_type(&j, 0) == J_ARR ? json_first(&j, 0) : 0, e = json_get(&j, o, "error");
        if (json_type(&j, e) == J_STR) json_str(&j, e, said, sizeof said);
        else { field(&j, e, "message", "", said, sizeof said); field(&j, e, "code", "", code, sizeof code); }
    }
    json_free(&j);
    return trouble_from(status, code);
}

/* ---------------------------------------------------------------- how each service did last */

/* In a question or in a test: what the settings page says of it.  A result is found by all that the request depended on (ID),
 * so after a change of the key, the model or the address there is none.  Known after a restart too, but for the service's
 * own words: state/direct-tried has a line for each, "<id> <trouble>" */
typedef uint8_t use_id[16];
static struct { use_id id; enum trouble what; long ms; char said[240]; } tried[USES]; static int ntried;     /* the oldest first; tried_lock, a leaf */
static use_id wanted[USES]; static int nwanted, trying;         /* tests to do, the first one under way; the thread that does them is there */
static pthread_mutex_t tried_lock = PTHREAD_MUTEX_INITIALIZER;

static void id_of(struct use u, use_id id)
{
    static const char *const f[] = { "service", "voice", "api", "effort", "language" }; struct buf b = { 0 }; char v[KEY_MAX];
    int from = strcmp(u.as, "live") ? u.o : json_get(&conf, u.o, "live");
    puts_(&b, u.as);
    put_json(&b, conf_str(from, "model", !strcmp(u.as, "listen") ? HEAR_MODEL : !strcmp(u.as, "speak") ? SAY_MODEL : "", v, sizeof v));
    put_json(&b, service_url(&conf, u.o, v, sizeof v)); put_json(&b, service_key(u.o, v, sizeof v));
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) put_json(&b, conf_str(from, f[i], "", v, sizeof v));
    crypto_blake2b(id, sizeof(use_id), (const uint8_t *)b.p, b.p ? b.n : 0);
    crypto_wipe(v, sizeof v); if (b.p) crypto_wipe(b.p, b.n);
    buf_free(&b);
}
static int id_in(use_id *list, int n, const use_id id) { for (int i = 0; i < n; i++) if (!memcmp(list[i], id, sizeof(use_id))) return i; return -1; }

static int tried_at(const use_id id)        /* its place in TRIED, -1; tried_lock held */
{
    static int loaded; char p[300], hex[33], what[16]; FILE *f;
    if (!loaded) {
        loaded = 1; state_path(p, sizeof p, "direct-tried");
        if ((f = fopen(p, "r"))) {
            while (ntried < USES && fscanf(f, "%32s %15s", hex, what) == 2) {
                int t = 0, ok = strlen(hex) == 32; unsigned v;
                for (int i = 0; ok && i < 16; i++) if ((ok = sscanf(hex + 2 * i, "%2x", &v) == 1)) tried[ntried].id[i] = (uint8_t)v;
                while (t < T_KINDS && strcmp(troubles[t].id, what)) t++;
                if (ok && t < T_KINDS) tried[ntried++].what = (enum trouble)t;
            }
            fclose(f);
        }
    }
    for (int i = 0; i < ntried; i++) if (!memcmp(tried[i].id, id, sizeof(use_id))) return i;
    return -1;
}
/* U's request ended with T, after MS (0: a question, whose time says little).  `said` has the service's words */
static void did_go(struct use u, enum trouble t, long ms)
{
    use_id id; char p[300], hex[33];
    if (t == T_CUT || t == T_HERE) return;
    id_of(u, id);
    pthread_mutex_lock(&tried_lock);
    int i = tried_at(id), new = i < 0 || tried[i].what != t;
    if (i < 0) {
        if (ntried == USES) memmove(tried, tried + 1, sizeof *tried * (size_t)--ntried);
        i = ntried++; memcpy(tried[i].id, id, sizeof id);
    }
    tried[i].what = t; tried[i].ms = ms; snprintf(tried[i].said, sizeof tried[i].said, "%s", t ? said : "");
    if (new) {                              /* (not after every question: it is flash) */
        struct buf b = { 0 };
        for (i = 0; i < ntried; i++) {
            for (int k = 0; k < 16; k++) snprintf(hex + 2 * k, 3, "%02x", tried[i].id[k]);
            puts_(&b, hex); puts_(&b, " "); puts_(&b, troubles[tried[i].what].id); puts_(&b, "\n");
        }
        state_path(p, sizeof p, "direct-tried");
        if (!b.bad) statefile_write(p, 0600, b.p, b.n);
        buf_free(&b);
    }
    pthread_mutex_unlock(&tried_lock);
}

/* ---------------------------------------------------------------- what a model does not take */

/* Some take no tools, not those of the connected services, or tools only without reasoning, and refuse the whole request.
 * It is asked again without, and what then worked is known for a while: they learn, and get new settings */
enum { NO_EFFORT = 1, NO_HANDS = 2, NO_TOOLS = 4 };
#define SPARE_S 600
static struct { use_id id; int no; unsigned hands; long long until; } spare[8]; static int spares;       /* note_lock.  hands: mcp_version() then */

static int spared(struct use u)             /* what U is not given now */
{
    use_id id; int no = 0; id_of(u, id);
    pthread_mutex_lock(&note_lock);
    for (int i = 0; i < 8; i++) if (limit_now() < spare[i].until && !memcmp(spare[i].id, id, sizeof id)) no = spare[i].no & (spare[i].hands == mcp_version() ? ~0 : ~NO_HANDS);
    pthread_mutex_unlock(&note_lock);
    return no;
}
static void spare_it(struct use u, int no)  /* U answered without NO */
{
    use_id id; int i = 0; id_of(u, id);
    pthread_mutex_lock(&note_lock);
    while (i < 8 && memcmp(spare[i].id, id, sizeof id)) i++;
    if (i == 8) i = spares++ % 8;
    memcpy(spare[i].id, id, sizeof id); spare[i].no = no; spare[i].hands = mcp_version(); spare[i].until = limit_now() + patience(SPARE_S);
    pthread_mutex_unlock(&note_lock);
}

/* ---------------------------------------------------------------- which speech service */

/* Listening and speaking each have a service and may have a second one ("backup"), which stands in when the first
 * fails.  Which comes first is as saved, or the one at home or in the cloud when somebody asked for that (state/speech) */
enum { HEAR, SAY };
static const char *const parts[] = { "listen", "speak" };
static struct { char base[256]; time_t until; } down[4]; static int down_at;        /* note_lock */

/* a server in this home: a private address, or a name only the home network knows */
int direct_home_url(const char *u)
{
    unsigned a, b; const char *h = strstr(u, "://"); if (!h) return 0;
    h += 3; size_t l = strcspn(h, ":/");
    if (sscanf(h, "%u.%u.%*u.%*u", &a, &b) == 2 && strspn(h, "0123456789.") == l) return a == 10 || a == 127 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b < 32);
    return !memchr(h, '.', l) || (l > 6 && !strncmp(h + l - 6, ".local", 6));
}
static int at_home(int o) { char u[256]; service_url(&conf, o, u, sizeof u); return direct_home_url(u); }
static int speech_wish(void)                /* 1 home, 0 cloud, -1 as saved */
{
    char p[300], w[12] = ""; FILE *f; state_path(p, sizeof p, "speech");
    if ((f = fopen(p, "r"))) { if (!fgets(w, sizeof w, f)) w[0] = 0; fclose(f); }
    return !strncmp(w, "home", 4) ? 1 : !strncmp(w, "cloud", 5) ? 0 : -1;
}
static int is_down(int o)
{
    char u[256]; int is = 0; service_url(&conf, o, u, sizeof u);
    pthread_mutex_lock(&note_lock);
    for (int i = 0; i < 4; i++) is |= down[i].until > mono() && !strcmp(down[i].base, u);
    pthread_mutex_unlock(&note_lock);
    return is;
}
static void went(int part, int o, enum trouble t)      /* how O's service did */
{
    char u[256]; int i = 0, well = !t; service_url(&conf, o, u, sizeof u);
    did_go((struct use){ parts[part], o }, t, 0);
    pthread_mutex_lock(&note_lock);
    while (i < 4 && strcmp(down[i].base, u)) i++;
    if (i == 4 && !well) { i = down_at++ % 4; snprintf(down[i].base, sizeof down[i].base, "%s", u); }
    if (i < 4) down[i].until = well ? 0 : mono() + DOWN_S;
    pthread_mutex_unlock(&note_lock);
}
/* PART's services in the order to try them: the first's token, the other's in *THEN (-1 none) */
static int service_of(int part, int *then)
{
    int a = json_get(&conf, 0, parts[part]), b = json_get(&conf, a, "backup"), wish = speech_wish(), t;
    if (b >= 0 && wish >= 0 && at_home(a) != wish && at_home(b) == wish) { t = a; a = b; b = t; }
    if (b >= 0 && is_down(a) && !is_down(b)) { t = a; a = b; b = t; }
    *then = b;
    return a;
}
/* the ring's colour while the Echo thinks and speaks: where speech goes; -1 the usual look */
static int colour_of(int home)
{
    char c[16]; unsigned v; conf_str(json_get(&conf, 0, "ring"), home ? "home" : "cloud", "", c, sizeof c);
    return c[0] == '#' && sscanf(c + 1, "%6x", &v) == 1 ? (int)v : -1;
}
static void colour(unsigned run, int home) { int c = colour_of(home); pthread_mutex_lock(&core_lock); if (run == gen) core_tint(c); pthread_mutex_unlock(&core_lock); }

/* The tools' (direct_tools.c): what is used now, after a change to WHERE when given */
static int speech_choice(const char *where, char *out, size_t cap)
{
    char p[300], w[16];
    if (where) {
        int want = !strcmp(where, "home"), ok = 1;
        for (int i = 0; i < 2; i++) { int a = json_get(&conf, 0, parts[i]), b = json_get(&conf, a, "backup"); ok &= at_home(a) == want || (b >= 0 && at_home(b) == want); }
        if (!ok) { snprintf(out, cap, "no %s speech service is set up for both listening and speaking; it can be added on the AI page", where); return -1; }
        state_path(p, sizeof p, "speech"); snprintf(w, sizeof w, "%s\n", where);
        if (statefile_write(p, 0644, w, strlen(w))) { snprintf(out, cap, "it could not be saved"); return -1; }
        pthread_mutex_lock(&note_lock); memset(down, 0, sizeof down); pthread_mutex_unlock(&note_lock);      /* asked for by name: tried at once */
    }
    int x, l = at_home(service_of(HEAR, &x)), s = at_home(service_of(SAY, &x));
    snprintf(out, cap, "listening: %s, speaking: %s", l ? "home" : "cloud", s ? "home" : "cloud");
    return 0;
}

/* an answer on its way: its body to DATA only when it is one, an error's kept */
struct answer { int status; struct buf *out; int (*data)(void *, const void *, size_t); void *arg; };
static int answer_head(void *arg, int status, long long length) { (void)length; ((struct answer *)arg)->status = status; return 0; }
static int answer_data(void *arg, const void *d, size_t n)
{
    struct answer *a = arg;
    return a->data && a->status >= 200 && a->status < 300 ? a->data(a->arg, d, n) : keep(a->out, d, n);
}

/* The seconds a request to BASE may take */
static int time_for(const char *base)
{
    const struct limit question = { NULL, question_end };
    return limit_s(limit_end(question_end ? &question : NULL, patience(hurry || !direct_home_url(base) ? CLOUD_S : QUESTION_S)));
}

/* POST BODY to BASE + PATH, with the service's key as its kind wants it.  T_NONE: a 2xx, its body in OUT (or given to
 * DATA); else OUT may hold what the server said */
static enum trouble ask(const char *what, const char *base, const char *path, const char *key, int anthropic, const char *type,
               const struct buf *body, struct buf *out, int (*data)(void *, const void *, size_t), void *arg)
{
    char url[600], auth[600], err[200] = ""; const char *hdr[4]; int h = 0; struct answer a = { 0, out, data, arg };
    said[0] = 0;
    if (body->bad) { fprintf(stderr, "direct: %s: out of memory\n", what); return T_REFUSED; }
    if ((size_t)snprintf(url, sizeof url, "%s%s", base, path) >= sizeof url) { fprintf(stderr, "direct: %s: address too long\n", what); return T_REFUSED; }
    hdr[h++] = type;
    if (key[0]) {
        if ((size_t)snprintf(auth, sizeof auth, anthropic ? "x-api-key: %s" : "Authorization: Bearer %s", key) >= sizeof auth) { fprintf(stderr, "direct: %s: key too long\n", what); return T_KEY; }
        hdr[h++] = auth;
    }
    if (anthropic) hdr[h++] = "anthropic-version: 2026-10-21";
    hdr[h] = NULL;
    struct http r = { .url = url, .headers = hdr, .body = body->p, .body_len = body->n, .agent = "hassmic", .verify = 1,
                      .connect_s = hurry ? 2 : 8, .total_s = time_for(base), .stop = stopper, .head = answer_head, .data = answer_data, .arg = &a };
    if (data) { r.low_s = r.total_s > SPEECH_S ? SPEECH_S : r.total_s; r.low_bytes = 1; r.total_s = 0; }       /* speech may last: only its silence counts */
    int rc = http_run(&r, err, sizeof err);
    if (rc == HTTP_OK && r.status >= 200 && r.status < 300) return T_NONE;
    if (rc == HTTP_CANCELLED || rc == HTTP_ENDED) return T_CUT;
    if (rc) { fprintf(stderr, "direct: %s: %s\n", what, err); snprintf(said, sizeof said, "%s", err); return unanswered(err); }
    if (out->p) mask_key(out->p, out->n, key);
    enum trouble t = trouble_of(r.status, out);
    fprintf(stderr, "direct: %s: HTTP %d (%s)\n", what, r.status, troubles[t].id);
    if (said[0]) log_private("direct: %s said: %s", what, said);
    return t;
}

static void le(struct buf *b, uint32_t v, int bytes) { while (bytes--) { char c = (char)(v & 255); put(b, &c, 1); v >>= 8; } }

/* The request's words, "" for none.  OpenAI's /audio/transcriptions, which others speak too (Groq, local Whispers) */
static enum trouble transcribe(int o, const int16_t *pcm, size_t n, char *text, size_t cap)
{
    static const char edge[] = "hassmic7d1f0c52e9";
    char base[256], key[400], model[100], lang[16]; struct buf b = { 0 }, out = { 0 }; struct json j = { 0 };
    service_url(&conf, o, base, sizeof base); service_key(o, key, sizeof key);
    conf_str(o, "model", HEAR_MODEL, model, sizeof model); conf_str(o, "language", "", lang, sizeof lang);
    const char *const part[][2] = { { "model", model }, { "response_format", "json" }, { "language", lang } };
    for (size_t i = 0; i < 3; i++) if (part[i][1][0]) {
        puts_(&b, "--"); puts_(&b, edge); puts_(&b, "\r\nContent-Disposition: form-data; name=\""); puts_(&b, part[i][0]);
        puts_(&b, "\"\r\n\r\n"); puts_(&b, part[i][1]); puts_(&b, "\r\n");
    }
    puts_(&b, "--"); puts_(&b, edge); puts_(&b, "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"request.wav\"\r\nContent-Type: audio/wav\r\n\r\n");
    puts_(&b, "RIFF"); le(&b, (uint32_t)(36 + n * 2), 4); puts_(&b, "WAVEfmt "); le(&b, 16, 4); le(&b, 1, 2); le(&b, 1, 2);
    le(&b, RATE, 4); le(&b, RATE * 2, 4); le(&b, 2, 2); le(&b, 16, 2); puts_(&b, "data"); le(&b, (uint32_t)(n * 2), 4);
    put(&b, pcm, n * 2);
    puts_(&b, "\r\n--"); puts_(&b, edge); puts_(&b, "--\r\n");
    enum trouble rc = ask("speech to text", base, "/audio/transcriptions", key, 0, "Content-Type: multipart/form-data; boundary=hassmic7d1f0c52e9", &b, &out, NULL, NULL);
    text[0] = 0;
    if (!rc && (!out.p || json_parse(&j, out.p, out.n) || !json_str(&j, json_get(&j, 0, "text"), text, cap))) {
        if (!j.t || json_get(&j, 0, "text") < 0) { fprintf(stderr, "direct: speech to text: an answer without text\n"); rc = T_ODD; }
    }
    json_free(&j); buf_free(&b); buf_free(&out);
    return rc;
}

/* The request's words from the first service that has them; *USED the one that did */
static enum trouble hear(const int16_t *pcm, size_t n, char *text, size_t cap, int *used)
{
    int then, o = service_of(HEAR, &then); enum trouble t;
    hurry = then >= 0; t = transcribe(o, pcm, n, text, cap); hurry = 0; *used = o;
    if (t == T_CUT) return t;
    went(HEAR, o, t);
    if (t && then >= 0) {
        fprintf(stderr, "direct: listening: the other service instead\n");
        enum trouble u = transcribe(then, pcm, n, text, cap); *used = then;
        if (u != T_CUT) went(HEAR, then, u);
        if (!u || u == T_CUT) return u;
    }
    return t;
}

/* What was said in the last minutes, in turns or live.  Kept in memory only.  turn_lock: a leaf */
static pthread_mutex_t turn_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { char *q, *did, *a; } turn[TURNS]; static int turns; static time_t turn_at;     /* did: the inside of an array, as tools_did writes it */
static void forget(int n)                   /* the N oldest; turn_lock held */
{
    for (int i = 0; i < n; i++) { free(turn[i].q); free(turn[i].did); free(turn[i].a); }
    memmove(turn, turn + n, (size_t)(turns - n) * sizeof *turn); turns -= n;
}
static void expire(void) { if (turns && mono() - turn_at > FORGET_S) forget(turns); }      /* turn_lock held */
/* A turn, in turns or live, is remembered once something was said or done for it.  DID: what was done, NULL nothing; A: what
 * was said, "" nothing.  Without what was done, an AI asked again does it again */
static void remember(const char *q, const char *did, const char *a)
{
    if (!a[0] && !(did && did[0])) return;
    if (!q[0]) q = "(not understood)";      /* (neither may be empty: Claude refuses such a message) */
    if (!a[0]) a = "(interrupted before anything was said)";
    pthread_mutex_lock(&turn_lock);
    expire();
    if (turns == TURNS) forget(1);
    char *kq = strdup(q), *kdid = strdup(did ? did : ""), *ka = strdup(a);
    if (kq && kdid && ka) { turn[turns].q = kq; turn[turns].did = kdid; turn[turns++].a = ka; turn_at = mono(); } else { free(kq); free(kdid); free(ka); }
    pthread_mutex_unlock(&turn_lock);
}

static const char prompt[] =
    "You are the voice assistant in a smart speaker. Your answer is read aloud: reply in one to three short spoken "
    "sentences unless asked for more, in plain words, without markdown, lists, links or emoji. Use your tools when a "
    "request needs one, and say only that something was done after its tool said so. What no tool of yours can do, such as "
    "looking things up online or controlling devices, you cannot do: say so. The question comes from speech recognition, so allow for "
    "misheard words.";

static void message(struct buf *b, const char *role, const char *text, int first)
{
    puts_(b, first ? "{\"role\":\"" : ",{\"role\":\""); puts_(b, role); puts_(b, "\",\"content\":"); put_json(b, text); puts_(b, "}");
}

/* a value of J as it was written, such as the AI's own turn, which goes back to it untouched */
static void raw(struct buf *b, const struct json *j, int t)
{
    if (t < 0) { puts_(b, "null"); return; }
    int str = json_type(j, t) == J_STR;
    put(b, j->s + j->t[t].start - str, (size_t)(j->t[t].end - j->t[t].start) + 2 * (size_t)str);
}
/* A tool's answer up to its text, which is to follow with "}" */
static void put_result(struct buf *b, int claude, int first, const char *id)
{
    if (claude) { puts_(b, first ? "" : ","); puts_(b, "{\"type\":\"tool_result\",\"tool_use_id\":"); }
    else puts_(b, ",{\"role\":\"tool\",\"tool_call_id\":");
    put_json(b, id); puts_(b, ",\"content\":");
}
/* What was done for turn I, added to TALK as this API writes it, whichever AI did it */
static void put_done(struct buf *talk, int claude, int i)
{
    struct buf all = { 0 }; struct json j = { 0 }; char id[16]; int n = 0;      /* (ids are ours, of the nine letters and digits that the strictest service takes) */
    puts_(&all, "["); puts_(&all, turn[i].did); puts_(&all, "]");
    if (!all.bad && !json_parse(&j, all.p, all.n) && json_len(&j, 0)) {
        puts_(talk, claude ? ",{\"role\":\"assistant\",\"content\":[" : ",{\"role\":\"assistant\",\"content\":null,\"tool_calls\":[");
        JSON_EACH(&j, 0, k) {
            snprintf(id, sizeof id, "past%d%04d", i, n);
            puts_(talk, n++ ? ",{\"id\":" : "{\"id\":"); put_json(talk, id);
            puts_(talk, claude ? ",\"type\":\"tool_use\",\"name\":" : ",\"type\":\"function\",\"function\":{\"name\":"); raw(talk, &j, json_get(&j, k, "name"));
            if (claude) { puts_(talk, ",\"input\":"); raw(talk, &j, json_get(&j, k, "args")); puts_(talk, "}"); }
            else { struct buf args = { 0 }; raw(&args, &j, json_get(&j, k, "args")); puts_(talk, ",\"arguments\":"); put_json(talk, args.p ? args.p : "{}"); puts_(talk, "}}"); talk->bad |= args.bad; buf_free(&args); }
        }
        puts_(talk, claude ? "]},{\"role\":\"user\",\"content\":[" : "]}"); n = 0;
        JSON_EACH(&j, 0, k) { snprintf(id, sizeof id, "past%d%04d", i, n); put_result(talk, claude, !n++, id); raw(talk, &j, json_get(&j, k, "told")); puts_(talk, "}"); }
        if (claude) puts_(talk, "]}");
    }
    json_free(&j); buf_free(&all);
}
/* TALK from its start: with EARLIER the last turns, what was done for them only where the model takes TOOLS; then Q */
static void begin_talk(struct buf *talk, int claude, int earlier, int tools, const char *q)
{
    talk->n = 0;
    if (earlier) {
        pthread_mutex_lock(&turn_lock); expire();
        for (int i = 0; i < turns; i++) { message(talk, "user", turn[i].q, !i); if (tools) put_done(talk, claude, i); message(talk, "assistant", turn[i].a, 0); }
        pthread_mutex_unlock(&turn_lock);
    }
    message(talk, "user", q, !talk->n);
}
/* The tools the AI asked for in J (ITS message), run, and all of it added to the conversation TALK and to DID: how many */
static int use_tools(int claude, const struct json *j, int its, const char *place, struct buf *talk, struct buf *did)
{
    int n = 0; char name[64], id[200]; const struct limit l = { stopper, question_end - patience(CLOUD_S) };      /* the AI has yet to say what came of it */
    puts_(talk, ",{\"role\":\"assistant\",\"content\":"); raw(talk, j, json_get(j, its, "content"));
    if (claude) puts_(talk, "},{\"role\":\"user\",\"content\":[");
    else { puts_(talk, ",\"tool_calls\":"); raw(talk, j, json_get(j, its, "tool_calls")); puts_(talk, "}"); }
    JSON_EACH(j, json_get(j, its, claude ? "content" : "tool_calls"), k) {
        struct buf told = { 0 }; int f = claude ? k : json_get(j, k, "function");
        if (claude && !json_streq(j, json_get(j, k, "type"), "tool_use")) continue;
        json_str(j, json_get(j, f, "name"), name, sizeof name); json_str(j, json_get(j, k, "id"), id, sizeof id);
        if (stop_run) puts_(&told, "{\"error\":\"the user interrupted\"}");
        else if (claude) { tools_run(name, j, json_get(j, f, "input"), place, &l, &told); tools_did(did, name, j, json_get(j, f, "input"), told.p); }
        else {                              /* its arguments are JSON in a string */
            int a = json_get(j, f, "arguments"); struct json args = { 0 }; size_t cap = a < 0 ? 3 : (size_t)(j->t[a].end - j->t[a].start) + 3; char *t = malloc(cap);
            if (t && (!json_str(j, a, t, cap) || !t[0])) strcpy(t, "{}");
            if (!t || json_parse(&args, t, strlen(t)) || json_type(&args, 0) != J_OBJ) puts_(&told, "{\"error\":\"the arguments were not valid JSON\"}");
            else { tools_run(name, &args, 0, place, &l, &told); tools_did(did, name, &args, 0, told.p); }
            json_free(&args); free(t);
        }
        put_result(talk, claude, !n++, id); put_json(talk, told.p ? told.p : "{}"); puts_(talk, "}");
        talk->bad |= told.bad; buf_free(&told);
    }
    if (claude) puts_(talk, "]}");
    return n;
}

/* What every AI is told before a question: how to answer, the time, the place */
static void told_first(struct buf *b)
{
    static __thread char sys[4096]; char place[100];
    puts_(b, conf_str(0, "prompt", prompt, sys, sizeof sys)); puts_(b, "\n\n"); tools_now(b);
    if (conf_str(0, "place", "", place, sizeof place)[0]) { puts_(b, " The speaker is in "); puts_(b, place); puts_(b, "."); }
}

/* ROUTE's answer to Q, the last turns sent along with EARLIER, and with its tools: to be freed, or NULL and *WHY.  DID: what it did for it */
static char *think(int route, const char *q, int earlier, struct buf *did, enum trouble *why)
{
    char kind[24], base[256], key[400], model[100], effort[16], place[100]; struct buf talk = { 0 }, about = { 0 }, say = { 0 };
    conf_str(route, "api", "openai", kind, sizeof kind);
    int claude = !strcmp(kind, "anthropic"), no = earlier ? spared((struct use){ "ai", route }) : NO_TOOLS, learned = 0;
    service_url(&conf, route, base, sizeof base);
    service_key(route, key, sizeof key); conf_str(route, "model", "", model, sizeof model);
    conf_str(route, "effort", claude ? "low" : "", effort, sizeof effort);     /* a spoken answer is waited for */
    conf_str(0, "place", "", place, sizeof place);
    told_first(&about);
    size_t bare = about.n;
    if (!(no & (NO_TOOLS | NO_HANDS))) mcp_about(&about, stopper);
    begin_talk(&talk, claude, earlier, !(no & NO_TOOLS), q);
    *why = T_ODD;
    for (int round = 0; round <= ROUNDS && !say.n; round++) {
        struct buf b = { 0 }, out = { 0 }; struct json j = { 0 }; int used = 0, tools = !(no & NO_TOOLS), lent = 0;
        const char *e = tools && (no & NO_EFFORT) ? "none" : effort;
        puts_(&b, "{\"model\":"); put_json(&b, model);
        if (claude) { puts_(&b, ",\"max_tokens\":4096,\"output_config\":{\"effort\":"); put_json(&b, e); puts_(&b, "},\"system\":"); put_json(&b, about.p ? about.p : ""); }   /* (thinking counts too) */
        else if (e[0]) { puts_(&b, ",\"reasoning_effort\":"); put_json(&b, e); }
        if (tools) { enum tool_style s = claude ? TOOLS_CLAUDE : TOOLS_CHAT; puts_(&b, ",\"tools\":["); tools_list(&b, s); if (!(no & NO_HANDS)) lent = mcp_list(&b, s); puts_(&b, "]"); }
        if (tools && round == ROUNDS) puts_(&b, claude ? ",\"tool_choice\":{\"type\":\"none\"}" : ",\"tool_choice\":\"none\"");      /* now it says what came of it (Claude wants to see the tools it used) */
        puts_(&b, ",\"messages\":[");
        if (!claude) { message(&b, "system", about.p ? about.p : "", 1); puts_(&b, ","); }
        put(&b, talk.p ? talk.p : "", talk.n); puts_(&b, "]}"); b.bad |= talk.bad | about.bad;
        *why = ask(model, base, claude ? "/messages" : "/chat/completions", key, claude, "Content-Type: application/json", &b, &out, NULL, NULL);
        if (*why == T_REFUSED && tools) {   /* once more without what it may be for: OpenAI's newer models take tools here only without reasoning, some local ones take none at all */
            int less = !claude && !(no & NO_EFFORT) && strstr(said, "reasoning_effort") ? NO_EFFORT : lent ? NO_HANDS : !claude && !did->n && strcasestr(said, "tool") ? NO_TOOLS : 0;
            if (less) {
                fprintf(stderr, "direct: %s: once more without %s\n", model, less == NO_EFFORT ? "reasoning" : less == NO_HANDS ? "the connected services' tools" : "tools");
                if (less != NO_EFFORT && about.p) about.p[about.n = bare] = 0;
                if (less == NO_TOOLS) begin_talk(&talk, claude, earlier, 0, q);
                no |= less; learned = 1; round--; buf_free(&b); buf_free(&out); continue;
            }
        }
        if (!*why) {
            *why = T_ODD;
            if (learned) { spare_it((struct use){ "ai", route }, no); learned = 0; }
            if (out.p && json_parse(&j, out.p, out.n)) json_free(&j), memset(&j, 0, sizeof j);
            int its = claude ? 0 : json_get(&j, json_first(&j, json_get(&j, 0, "choices")), "message");
            char *t = malloc(out.n + 1);    /* (unescaped it is never longer) */
            if (j.t && round < ROUNDS && (claude ? json_streq(&j, json_get(&j, 0, "stop_reason"), "tool_use") : json_len(&j, json_get(&j, its, "tool_calls")) > 0)) used = use_tools(claude, &j, its, place, &talk, did);
            else if (t && j.t && claude) {
                if (json_streq(&j, json_get(&j, 0, "stop_reason"), "refusal")) puts_(&say, "Sorry, I can't help with that one.");
                else JSON_EACH(&j, json_get(&j, 0, "content"), k)
                    if (json_streq(&j, json_get(&j, k, "type"), "text") && json_str(&j, json_get(&j, k, "text"), t, out.n + 1)) puts_(&say, t);
            } else if (t && j.t && json_str(&j, json_get(&j, its, "content"), t, out.n + 1)) puts_(&say, t);
            free(t);
            if (!say.n && !used) fprintf(stderr, "direct: %s: an answer without text\n", model);
        }
        json_free(&j); buf_free(&b); buf_free(&out);
        if (!used) break;
    }
    buf_free(&talk); buf_free(&about);
    if (say.bad || !say.n) { buf_free(&say); return NULL; }
    *why = T_NONE;
    return say.p;
}

/* ---------------------------------------------------------------- the reply */

struct speech { unsigned gen; int began, odd; char half; };

static int speech_data(void *arg, const void *d, size_t n)
{
    struct speech *s = arg; const char *p = d;
    if (!s->began) {
        pthread_mutex_lock(&core_lock);
        if (s->gen == gen) { core_tts_begin(TTS_RATE, 1, 0); s->began = 1; }
        pthread_mutex_unlock(&core_lock);
        if (!s->began) return 1;
    }
    if (core_tts_flushing()) return 1;      /* the wake word or the button cut it */
    if (s->odd && n) { char w[2] = { s->half, *p++ }; n--; s->odd = 0; core_tts_data(w, 2); }     /* a sample over two pieces */
    if (n & 1) { s->half = p[n - 1]; s->odd = 1; n--; }
    if (n) core_tts_data(p, n);
    /* half a minute ahead at most: the server waits meanwhile */
    while (core_tts_queued() > 30 * TTS_RATE * 2 && !stop_run && !core_tts_flushing()) nanosleep(&(struct timespec){ 0, 50000000 }, NULL);
    return 0;
}

/* TEXT as speech, piece by piece to DATA */
static enum trouble voice_it(int o, const char *text, int (*data)(void *, const void *, size_t), void *arg)
{
    char base[256], key[400], model[100], voice[100], cut[SAY_MAX + 1]; struct buf b = { 0 }, out = { 0 };
    size_t n = strlen(text);
    if (n > SAY_MAX) { n = SAY_MAX; while (n && ((unsigned char)text[n] & 0xc0) == 0x80) n--; }     /* a whole character */
    memcpy(cut, text, n); cut[n] = 0;
    service_url(&conf, o, base, sizeof base); service_key(o, key, sizeof key);
    conf_str(o, "model", SAY_MODEL, model, sizeof model); conf_str(o, "voice", SAY_VOICE, voice, sizeof voice);
    puts_(&b, "{\"model\":"); put_json(&b, model); puts_(&b, ",\"voice\":"); put_json(&b, voice);
    puts_(&b, ",\"response_format\":\"pcm\",\"input\":"); put_json(&b, cut); puts_(&b, "}");
    enum trouble t = ask("text to speech", base, "/audio/speech", key, 0, "Content-Type: application/json", &b, &out, data, arg);
    buf_free(&b); buf_free(&out);
    return t;
}

/* TEXT ends in a question, in any script (the Greek mark is a semicolon), whatever quote or bracket closes after it */
static int asks(const char *text)
{
    static const char *const mark[] = { "?", "\uff1f", "\u061f", ";", "\u037e" };
    static const char *const after[] = { " ", "\n", "\r", "\t", "\"", "'", ")", "]", "*", "_", "!", "\u00a0", "\u00bb", "\u200f", "\u2019", "\u201c", "\u201d", "\u203a", "\u3000", "\u300d", "\u300f", "\uff01", "\uff09" };
    size_t n = strlen(text);
#define ENDS(w) (n >= strlen(w) && !memcmp(text + n - strlen(w), w, strlen(w)))
    for (size_t i = 0; i < sizeof after / sizeof *after; i++) if (ENDS(after[i])) { n -= strlen(after[i]); i = (size_t)-1; }
    for (size_t i = 0; i < sizeof mark / sizeof *mark; i++) if (ENDS(mark[i])) return 1;
#undef ENDS
    return 0;
}
/* 1: TEXT is (being) spoken, and the run ends with the playback.  LISTEN: then the user is heard without the wake word */
static int speak(unsigned run, const char *text, int listen)
{
    struct speech s = { .gen = run }; int then, o = service_of(SAY, &then); enum trouble t;
    if (!at_home(o)) colour(run, 0);
    question_end = 0;                       /* also why there is no answer is to be heard */
    hurry = then >= 0; t = voice_it(o, text, speech_data, &s); hurry = 0;
    if (t != T_CUT) went(SAY, o, t);
    if (t && t != T_CUT && !s.began && then >= 0) {
        fprintf(stderr, "direct: speaking: the other service instead\n");
        colour(run, at_home(then));
        if ((t = voice_it(then, text, speech_data, &s)) != T_CUT) went(SAY, then, t);
    }
    if (t) noted(t, "Speaking");
    if (listen && !t && s.began) {          /* (as Home Assistant's continue_conversation) */
        pthread_mutex_lock(&core_lock); if (run == gen && !core_tts_flushing()) core_restart_after(); pthread_mutex_unlock(&core_lock);
    }
    if (s.began) core_tts_end();            /* also for one cut short: main.c waits for it before the next run */
    return s.began;
}
/* the same as the answer to a request, whose words go to the Show's screen too */
static int say(unsigned run, const char *text, int listen)
{
    pthread_mutex_lock(&core_lock); if (run == gen) screen_words(SCREEN_WORDS_REPLY, text); pthread_mutex_unlock(&core_lock);
    return speak(run, text, listen);
}
static int reply(unsigned run, const char *text) { return say(run, text, 0); }

/* ---------------------------------------------------------------- a live conversation (live.c, docs/live.md) */

/* ROUTE's "live" settings while that is switched on, else -1 */
static int live_of(int route)
{
    int l = json_get(&conf, route, "live");
    return json_bool(&conf, json_get(&conf, l, "on"), 0) ? l : -1;
}
static int live_flag(int route, const char *key) { return json_bool(&conf, json_get(&conf, live_of(route), key), 0); }

/* A word of the list NAMES (commas between) that T begins with: what follows it, else NULL */
static const char *after_any(const char *t, const char *names)
{
    char one[64];
    while (names && *names) {
        size_t n = strcspn(names, ","); const char *a;
        snprintf(one, sizeof one, "%.*s", (int)n, names);
        if ((a = after(t, one))) return a;
        names += n + (names[n] == ',');
    }
    return NULL;
}
/* The AI that TEXT wants to talk with ("talk to Gemini about ...", "let's talk"), by its names, its title or what its
 * service is called: its route, or -1.  *REST: what is said after it */
static int partner_of(const char *text, const char **rest)
{
    static const char lead[] = "alexa,hey,please,can i,could i,i want to,i'd like to,let me,let's,let\u2019s,lets";
    static const char with[] = "talk to,talk with,speak to,speak with,chat to,chat with,have a conversation with,start a conversation with,start a live conversation with";
    static const char any[] = "let's talk,let\u2019s talk,lets talk,let's chat,let\u2019s chat,talk live,start a conversation,start a live conversation,have a conversation";
    const char *t = text, *a; int routes = json_get(&conf, 0, "routes"); char name[80], service[20];
    if ((a = after_any(t, "alexa,hey")) && *a) t = a;
    if ((a = after_any(t, any)) && (!*a || after_any(a, "about,live,now,please"))) {
        *rest = a;
        JSON_EACH(&conf, routes, r) if (live_of(r) >= 0) return r;
        return -1;
    }
    for (int i = 0; i < 2; i++) if ((a = after_any(t, lead)) && *a) t = a;
    if (!(t = after_any(t, with)) || !*t) return -1;
    JSON_EACH(&conf, routes, r) {
        JSON_EACH(&conf, json_get(&conf, r, "names"), k) if (json_str(&conf, k, name, sizeof name) && (*rest = after(t, name))) return r;
        if (json_str(&conf, json_get(&conf, r, "title"), name, sizeof name) && (*rest = after(t, name))) return r;
    }
    JSON_EACH(&conf, routes, r)
        if (live_of(r) >= 0 && (*rest = after_any(t, live_named(conf_str(live_of(r), "service", "", service, sizeof service))))) return r;
    return -1;
}

static enum trouble live_trouble(const struct live_fault *f)
{
    if (f->status == LIVE_CUT) return T_CUT;
    if (f->status == LIVE_BUSY) { snprintf(said, sizeof said, "%.239s", f->said); return T_HERE; }
    if (f->said[0] == '{' || f->said[0] == '[') return trouble_of(f->status, &(struct buf){ .p = (char *)f->said, .n = strlen(f->said) });      /* the body of a refusal */
    snprintf(said, sizeof said, "%.239s", f->said);
    if (f->status == 400 && strcasestr(said, "is not found")) return T_MODEL;       /* (Gemini closes with 1008 and "models/x is not found for API version ...") */
    return f->status ? trouble_from(f->status, f->code) : unanswered(said);
}
static void live_over(const char *name, const struct live_fault *f);

/* The last turns for a conversation's instructions, which every service takes alike (how, or whether, it takes them as
 * messages of their own differs, and changes) */
static void put_turns(struct buf *b)
{
    pthread_mutex_lock(&turn_lock); expire();
    if (turns) puts_(b, " The user and you spoke before, in the last minutes. What was said, the oldest first, for when the user comes back to it: [");
    for (int i = 0; i < turns; i++) {
        char part[1000]; size_t n = strlen(turn[i].a);          /* a long answer's beginning will do */
        if (n >= sizeof part) { n = sizeof part - 1; while (n && ((unsigned char)turn[i].a[n] & 0xc0) == 0x80) n--; }
        memcpy(part, turn[i].a, n); part[n] = 0;
        puts_(b, i ? ",{\"user\":" : "{\"user\":"); put_json(b, turn[i].q); puts_(b, ",\"you\":"); put_json(b, part);
        if (turn[i].did[0]) { puts_(b, ",\"your_tools\":["); puts_(b, turn[i].did); puts_(b, "]"); }
        puts_(b, "}");
    }
    if (turns) puts_(b, "]");
    pthread_mutex_unlock(&turn_lock);
}

/* Connects to ROUTE's live service (TRY_: only that); FIRST or PCM is what the user said to begin with */
static int live_with(int route, const char *first, const int16_t *pcm, size_t n, int try_, struct live_fault *f)
{
    static const char more[] = " This is a live conversation: the user hears you while you speak and may interrupt you at any time. Take short turns, as people do when they talk. "
        "When the user says goodbye or wants to stop, say goodbye in a few words and use end_conversation. Use it as well after you started music or the radio, which cannot be heard "
        "during a conversation. What is clearly not said to you needs no answer.";
    int l = json_get(&conf, route, "live"), rc, without = 0; char service[20], url[256], key[400], model[100], voice[64], name[80], place[100]; struct buf about = { 0 };
    told_first(&about); puts_(&about, more); if (!try_) put_turns(&about);
    size_t bare = about.n;
    struct live_ask a = { .service = conf_str(l, "service", "", service, sizeof service), .url = service_url(&conf, route, url, sizeof url), .key = service_key(route, key, sizeof key),
        .model = conf_str(l, "model", "", model, sizeof model), .voice = conf_str(l, "voice", "", voice, sizeof voice), .name = conf_str(route, "title", "that AI", name, sizeof name),
        .place = conf_str(0, "place", "", place, sizeof place), .first = first, .pcm = pcm, .n = n, .over = live_over, .kept = remember, .lent = !spared((struct use){ "live", route }) };
    for (;;) {
        if (a.lent) mcp_about(&about, stopper);
        a.about = about.p ? about.p : "";
        rc = try_ ? live_try(&a, f) : live_talk(&a, stopper, f);
        if (!rc || !f->lent || live_trouble(f) != T_REFUSED) break;
        fprintf(stderr, "direct: live: once more without the connected services' tools\n");     /* perhaps it was for one of theirs */
        a.lent = 0; without = 1; about.p[about.n = bare] = 0;
    }
    if (!rc && without) spare_it((struct use){ "live", route }, NO_HANDS);
    crypto_wipe(key, sizeof key); buf_free(&about);
    return rc;
}

/* ---------------------------------------------------------------- the worker */

static int mine(unsigned run) { pthread_mutex_lock(&core_lock); int r = run == gen; pthread_mutex_unlock(&core_lock); return r; }
static void failed(unsigned run) { pthread_mutex_lock(&core_lock); if (run == gen) core_error(); pthread_mutex_unlock(&core_lock); }

/* The run goes over into a conversation with ROUTE, or ends with the reason why not */
static void go_live(unsigned run, int route, const char *first, const int16_t *pcm, size_t n)
{
    char name[80], sorry[300]; struct live_fault f;
    conf_str(route, "title", "that AI", name, sizeof name);
    colour(run, at_home(route));
    if (!live_with(route, first, pcm, n, 0, &f)) {
        noted(T_NONE, name); did_go((struct use){ "live", route }, T_NONE, 0);
        pthread_mutex_lock(&core_lock); if (run == gen) core_pipeline_finish(); pthread_mutex_unlock(&core_lock);
        return;
    }
    enum trouble t = live_trouble(&f);
    if (t == T_CUT || !mine(run)) return;
    if (t == T_HERE) snprintf(sorry, sizeof sorry, troubles[t].say, said);
    else {
        fprintf(stderr, "direct: live: no conversation (%s)\n", troubles[t].id);
        if (said[0]) log_private("direct: live: %s said: %s", name, said);
        noted(t, name); did_go((struct use){ "live", route }, t, 0);
        snprintf(sorry, sizeof sorry, troubles[t].say, name);
    }
    if (!reply(run, sorry)) failed(run);
}

/* What was said after the live wake word is a "stop" for a ring or the music, and that is done: 1.  Its words are only
 * found out while there is something to stop: they take a moment, and the conversation does not need them */
static int live_stopped(unsigned run, const int16_t *pcm, size_t n)
{
    char text[2048]; int used, done = 0;
    pthread_mutex_lock(&core_lock); int may = run == gen && core_may_stop(); pthread_mutex_unlock(&core_lock);
    if (!may || !n) return 0;
    if (hear(pcm, n, text, sizeof text, &used)) return !mine(run);      /* (nobody knows: to the AI) */
    pthread_mutex_lock(&core_lock);
    if (run != gen) done = 1; else if (*skip(text)) done = core_transcript_stop(text);
    pthread_mutex_unlock(&core_lock);
    return done;
}

/* WORD: the live wake word began it, and what was said goes to its AI as it is.  FOLLOW: it answers the FOLLOWth question in a
 * row of the AI that spoke last */
static void answer(unsigned run, const int16_t *pcm, size_t n, int word, int follow)
{
    static use_id asker; use_id id;
    char text[2048], name[80], sorry[320] = ""; const char *q; enum trouble t; int used, then;
    question_end = limit_now() + patience(QUESTION_S);
    if (conf_load()) { failed(run); return; }
    if (word) JSON_EACH(&conf, json_get(&conf, 0, "routes"), r)
        if (conf_str(live_of(r), "wake", "", name, sizeof name)[0]) {
            mcp_fresh(&conf);
            if (!live_stopped(run, pcm, n)) go_live(run, r, NULL, pcm, n);
            return;
        }
    colour(run, at_home(service_of(HEAR, &then)));
    mcp_fresh(&conf);                       /* while the words are being found out */
    if ((t = hear(pcm, n, text, sizeof text, &used))) {
        noted(t, "Listening");
        if (t == T_CUT || !mine(run)) return;
        snprintf(sorry, sizeof sorry, troubles[t].say, "the speech recognition");       /* (the voice may be another service) */
        if (!reply(run, sorry)) failed(run);
        return;
    }
    colour(run, at_home(used));
    pthread_mutex_lock(&core_lock);
    int go = run == gen;
    if (go && !*skip(text)) { core_no_speech(); go = 0; }
    else if (go && core_transcript(text)) { screen_words(SCREEN_WORDS_RUN, NULL); go = 0; }     /* "stop": done, and the run is over */
    else if (go) screen_words(SCREEN_WORDS_HEARD, text);
    pthread_mutex_unlock(&core_lock);
    if (!go) return;
    log_private("direct: heard: %s", text);
    int route = partner_of(text, &q);
    if (route >= 0 && live_of(route) >= 0) { mcp_fresh(&conf); go_live(run, route, *q ? text : NULL, NULL, 0); return; }
    if (route >= 0 && !*q) {                /* nothing but its name, and it cannot */
        snprintf(sorry, sizeof sorry, json_get(&conf, route, "live") >= 0 ? "Live conversations are switched off for %s. My settings page has the switch." : "%s can't hold a live conversation. Just ask it something.",
                 conf_str(route, "title", "that AI", name, sizeof name));
        if (!reply(run, sorry)) failed(run);
        return;
    }
    if (route < 0) {
        int routes = json_get(&conf, 0, "routes"), usual = json_first(&conf, routes);
        if (follow) JSON_EACH(&conf, routes, r) if (id_of((struct use){ "ai", r }, id), !memcmp(id, asker, sizeof id)) usual = r;
        route = route_of(text, usual, &q);
    }
    if (route >= 0 && live_flag(route, "always")) { go_live(run, route, q, NULL, 0); return; }
    if (route < 0) { fprintf(stderr, "direct: no routes in direct.json\n"); failed(run); return; }
    conf_str(route, "title", "that AI", name, sizeof name);
    LOGT(LOG_REQUESTS, "direct: asking %s\n", name);
    struct buf did = { 0 }; char *a = think(route, q, 1, &did, &t);
    int on = mine(run);
    if (on) { noted(t, name); did_go((struct use){ "ai", route }, t, 0); }
    if (on && !a) {
        size_t k = did.n ? (size_t)snprintf(sorry, sizeof sorry, "I started on that, but couldn't finish. ") : 0;
        snprintf(sorry + k, sizeof sorry - k, troubles[t].say, name);
    }
    if (did.n || (on && a)) remember(q, did.bad ? NULL : did.p, !on ? "" : a ? a : sorry);
    buf_free(&did);
    int question = a && follow < ASKS && strlen(a) <= SAY_MAX && asks(a);
    if (question) id_of((struct use){ "ai", route }, asker);
    if (on && !say(run, a ? a : sorry, question)) failed(run);
    free(a);
}

/* Reminders that came due (direct_tools.c), spoken once the Echo is free.  core_lock */
static struct { char id[24], text[200]; } due[4]; static int ndue;
static void say_later(const char *id, const char *text)
{
    pthread_mutex_lock(&core_lock);
    if (ndue == 4) memmove(due, due + 1, sizeof *due * (size_t)--ndue);
    snprintf(due[ndue].id, sizeof due[ndue].id, "%s", id); snprintf(due[ndue].text, sizeof due[ndue].text, "%s", text); ndue++;
    pthread_cond_signal(&wake_worker);
    pthread_mutex_unlock(&core_lock);
}
#define LIVE_OVER "live"                    /* the id of what is said once and is no reminder: a conversation broke off */
static void live_over(const char *name, const struct live_fault *f)
{
    char words[200]; enum trouble t = f ? live_trouble(f) : T_NONE;
    if (t == T_NONE || t == T_CUT) return;
    if (said[0]) log_private("direct: live: %s said: %s", name, said);
    noted(t, name);
    snprintf(words, sizeof words, t == T_REACH ? "Sorry, the connection to %s broke off." : troubles[t].say, name);
    say_later(LIVE_OVER, words);
}
static void remind(void)
{
    char id[24], text[200], words[480]; unsigned run;
    pthread_mutex_lock(&core_lock);
    snprintf(id, sizeof id, "%s", due[0].id); snprintf(text, sizeof text, "%s", due[0].text);
    memmove(due, due + 1, sizeof *due * (size_t)--ndue);
    run = gen; stop_run = 0;
    pthread_mutex_unlock(&core_lock);
    int once = !strcmp(id, LIVE_OVER);
    if (once) snprintf(words, sizeof words, "%s", text);
    else snprintf(words, sizeof words, strncmp(id, SENSE_ALERT, sizeof SENSE_ALERT - 1) ? "Here's your reminder: %s. Again: %s." : "%s Again: %s", text, text);
    if ((!conf_load() && speak(run, words, 0)) || once) return;
    pthread_mutex_lock(&core_lock);         /* no voice for it: it rings, with its words on the page and the screen */
    if (run == gen) core_timer_finished(id, text, 0);
    else if (ndue < 4) { snprintf(due[ndue].id, sizeof due[ndue].id, "%s", id); snprintf(due[ndue].text, sizeof due[ndue].text, "%s", text); ndue++; }     /* a request came first: after it */
    pthread_mutex_unlock(&core_lock);
}

static void *worker(void *arg)
{
    int16_t *pcm = arg;
    for (;;) {
        pthread_mutex_lock(&core_lock);
        while (!job && !(ndue && core_state() == IDLE && !live_on())) {
            struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec++;
            if (ndue) pthread_cond_timedwait(&wake_worker, &core_lock, &t); else pthread_cond_wait(&wake_worker, &core_lock);
        }
        if (!job) { pthread_mutex_unlock(&core_lock); remind(); continue; }
        int what = job, word = by_word, follow = follows; unsigned run = gen; size_t n = mic_n;
        job = JOB_NONE; stop_run = 0;
        memcpy(pcm, mic, n * 2);            /* the next request may begin meanwhile */
        if (what == JOB_SILENCE) core_no_speech();
        else { core_mic_off(); if (core_state() == LISTENING) core_set_state(THINKING); }
        pthread_mutex_unlock(&core_lock);
        if (what == JOB_ANSWER) answer(run, pcm, n, word, follow);
    }
    return NULL;
}

/* ---------------------------------------------------------------- the settings page (web.c /api/direct) */

static atomic_int running;                  /* this start is in direct mode */
int direct_running(void) { return atomic_load(&running); }

static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;
#define NAMES_MAX 8

static void put_pair(struct buf *b, const char *key, const char *v) { puts_(b, ",\""); puts_(b, key); puts_(b, "\":"); put_json(b, v); }

/* J's OBJ KEY into OUT, "" for none.  -1: longer than CAP - 1, or (PLAIN) not printable ASCII without spaces */
static int take(const struct json *j, int obj, const char *key, int plain, char *out, size_t cap)
{
    int t = json_get(j, obj, key); out[0] = 0;
    if (t < 0 || json_type(j, t) == J_NULL) return 0;
    if (json_type(j, t) != J_STR || (size_t)(j->t[t].end - j->t[t].start) >= 6 * cap) return -1;
    char *big = malloc(6 * cap); int bad = !big;
    if (big) {
        json_str(j, t, big, 6 * cap); bad = strlen(big) >= cap;
        for (const char *c = big; !bad && *c; c++) bad = (unsigned char)*c < 0x20 || (plain && ((unsigned char)*c < 0x21 || (unsigned char)*c > 0x7e));
        if (!bad) strcpy(out, big);
        free(big);
    }
    return bad ? -1 : 0;
}

/* The entry of the saved settings that WHAT names ("listen", "speak", either with "-backup", a route's number, that after
 * "live-", "connection-" and its number), -1 none */
static int entry(const char *what)
{
    if (!strcmp(what, "listen") || !strcmp(what, "speak")) return json_get(&conf, 0, what);
    if (!strcmp(what, "listen-backup")) return json_get(&conf, json_get(&conf, 0, "listen"), "backup");
    if (!strcmp(what, "speak-backup")) return json_get(&conf, json_get(&conf, 0, "speak"), "backup");
    int link = !strncmp(what, "connection-", 11); if (link) what += 11;
    if (!strncmp(what, "live-", 5)) what += 5;
    if (!isdigit((unsigned char)what[0])) return -1;
    int n = atoi(what), i = 0;
    JSON_EACH(&conf, json_get(&conf, 0, link ? "connections" : "routes"), r) if (i++ == n) return r;
    return -1;
}

static int fresh_id(char id[17])            /* a word nothing had before: 0, or -1 */
{
    uint8_t r[8]; FILE *f = fopen("/dev/urandom", "rb"); int ok = f && fread(r, sizeof r, 1, f) == 1;
    if (f) fclose(f);
    for (int i = 0; ok && i < 8; i++) snprintf(id + 2 * i, 3, "%02x", r[i]);
    return ok ? 0 : -1;
}

/* What all entries have, from J's OBJ into B: address and model.  A key typed for all that goes to its service is left to
 * put_keys; one of its own ("own": true with a key just typed, else its label) goes into OWN (NULL: there is no such thing
 * here), as "keys" has them.  0, or -1 and why in ERR */
static int put_service(struct buf *b, const struct json *j, int obj, const char *who, struct buf *own, char *err, size_t cap)
{
    char url[256], model[100], key[KEY_MAX], label[20] = ""; int mine = json_get(j, obj, "own"), typed;
    if (take(j, obj, "url", 1, url, sizeof url) || (url[0] && strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) || strpbrk(url, "@?#")) {
        snprintf(err, cap, "%s: the address must start with https:// or http://", who); return -1; }
    if (take(j, obj, "model", 1, model, sizeof model)) { snprintf(err, cap, "%s: that is not a model's name", who); return -1; }
    if (take(j, obj, "key", 1, key, KEY_MAX)) { snprintf(err, cap, "%s: that is not a key", who); return -1; }
    if (url[0]) put_pair(b, "url", url);
    if (model[0]) put_pair(b, "model", model);
    if (!own || mine < 0) return 0;
    service_url(j, obj, url, sizeof url); typed = key[0] != 0;
    if (typed ? fresh_id(label) : take(j, obj, "own", 1, label, sizeof label) || !own_key(label, url, key, sizeof key)) {
        snprintf(err, cap, "%s: its own key has to be typed again", who); return -1; }
    put_pair(b, "own", label);
    puts_(own, ",{\"url\":"); put_json(own, url); put_pair(own, "own", label); put_pair(own, "key", key); puts_(own, "}");
    crypto_wipe(key, sizeof key);
    return 0;
}
/* The keys of all that J uses: the one it brings, else the one the Echo has for that address, and OWN.  Others are forgotten */
static void put_keys(struct buf *b, const struct json *j, const struct buf *own)
{
    char url[256], had[256], key[KEY_MAX]; struct use u[USES]; int n = 0, k = 0, all = uses(j, u);
    for (int i = 0; i < all; i++) if (json_get(j, u[i].o, "own") < 0) u[n++] = u[i];
    puts_(b, ",\"keys\":[");
    for (int i = 0, old; i < n; i++) {
        service_url(j, u[i].o, url, sizeof url);
        for (old = 0; old < i && strcmp(service_url(j, u[old].o, had, sizeof had), url); ) old++;
        if (old < i || (!key_at(j, url, key, sizeof key) && !key_at(&conf, url, key, sizeof key))) continue;
        puts_(b, k++ ? ",{\"url\":" : "{\"url\":"); put_json(b, url); put_pair(b, "key", key); puts_(b, "}");
    }
    if (own->n) put(b, own->p + !k, own->n - !k);
    b->bad |= own->bad;
    puts_(b, "]");
    crypto_wipe(key, sizeof key);
}

/* An AI's live conversations, for WHO: kept while they are switched off too.  *WAKES: AIs with a wake word of their own */
static int put_live(struct buf *b, const struct json *j, int l, const char *who, const char *api, int *wakes, char *err, size_t cap)
{
    static const char *const key[] = { "service", "model", "voice", "wake" }; char v[4][100]; int on = json_bool(j, json_get(j, l, "on"), 0);
    for (int i = 0; i < 4; i++) if (take(j, l, key[i], 1, v[i], i == 1 ? 100 : 64)) { snprintf(err, cap, "%s: that is not a live %s", who, i == 3 ? "wake word" : key[i]); return -1; }
    if (!strcmp(api, "anthropic") || !live_named(v[0])) { snprintf(err, cap, "%s cannot talk live", who); return -1; }
    if (on && v[3][0] && ++*wakes > 1) { snprintf(err, cap, "only one AI can have a wake word of its own"); return -1; }
    puts_(b, on ? ",\"live\":{\"on\":true" : ",\"live\":{\"on\":false");
    puts_(b, json_bool(j, json_get(j, l, "always"), 0) ? ",\"always\":true" : ",\"always\":false");
    for (int i = 0; i < 4; i++) if (v[i][0]) put_pair(b, key[i], v[i]);
    puts_(b, "}");
    return 0;
}

/* every route's names so far, to find one given twice */
static int put_route(struct buf *b, const struct json *j, int r, struct buf *own, char names[][64], int *nn, int *wakes, char *err, size_t cap)
{
    char title[80], api[16], effort[16]; int k = 0;
    if (take(j, r, "title", 0, title, sizeof title) || !title[0]) { snprintf(err, cap, "every AI needs a title of at most 79 letters"); return -1; }
    if (take(j, r, "api", 1, api, sizeof api) || (strcmp(api, "anthropic") && strcmp(api, "openai"))) { snprintf(err, cap, "%s: unknown kind of service", title); return -1; }
    if (take(j, r, "effort", 1, effort, sizeof effort)) { snprintf(err, cap, "%s: unknown effort", title); return -1; }
    if (json_get(j, r, "model") < 0 || !j->t[json_get(j, r, "model")].end || json_streq(j, json_get(j, r, "model"), "")) { snprintf(err, cap, "%s: which model?", title); return -1; }
    puts_(b, "{\"title\":"); put_json(b, title); put_pair(b, "api", api);
    if (effort[0]) put_pair(b, "effort", effort);
    if (put_service(b, j, r, title, own, err, cap)) return -1;
    if (json_type(j, json_get(j, r, "live")) == J_OBJ && put_live(b, j, json_get(j, r, "live"), title, api, wakes, err, cap)) return -1;
    puts_(b, ",\"names\":[");
    JSON_EACH(j, json_get(j, r, "names"), t) {
        char *n = names[*nn];
        if (k == NAMES_MAX) { snprintf(err, cap, "%s: at most %d names", title, NAMES_MAX); return -1; }
        if (json_type(j, t) != J_STR || j->t[t].end - j->t[t].start > 60 || !json_str(j, t, n, 64) || !*skip(n)) { snprintf(err, cap, "%s: a name must be a word or a few, of at most 60 letters", title); return -1; }
        for (int i = 0; i < *nn; i++) { const char *a = after(n, names[i]); if (a && !*a) { snprintf(err, cap, "two AIs have the name \"%s\"", n); return -1; } }
        if (k++) puts_(b, ",");
        put_json(b, n); ++*nn;
    }
    puts_(b, "]}");
    return 0;
}

/* An outside service whose tools the AIs may use (direct_mcp.c).  Its token is its own: given, or it stays ("keep": the saved
 * connection that has it), and then only for the address it was given for: whoever is logged in here cannot have the Echo
 * send a token it holds somewhere else */
static int put_connection(struct buf *b, const struct json *j, int o, char *err, size_t cap)
{
    char title[64], url[256], tool[136], key[KEY_MAX], keep_[20], now[256], was[256]; int n = 0;
    if (take(j, o, "title", 0, title, sizeof title) || !title[0]) { snprintf(err, cap, "every connection needs a title of at most 63 letters"); return -1; }
    if (take(j, o, "url", 1, url, sizeof url) || !url[0]) { snprintf(err, cap, "%s: which address?", title); return -1; }
    puts_(b, "{\"title\":"); put_json(b, title); puts_(b, json_bool(j, json_get(j, o, "on"), 1) ? ",\"on\":true" : ",\"on\":false");
    if (put_service(b, j, o, title, NULL, err, cap)) return -1;
    take(j, o, "key", 1, key, sizeof key);
    if (!key[0] && !take(j, o, "keep", 1, keep_, sizeof keep_) && !strncmp(keep_, "connection-", 11)) {
        int e = entry(keep_);
        if (e >= 0) conf_str(e, "key", "", key, sizeof key);
        if (key[0] && strcmp(service_url(j, o, now, sizeof now), service_url(&conf, e, was, sizeof was))) {
            crypto_wipe(key, sizeof key); snprintf(err, cap, "%s: a new address takes its token again", title); return -1; }
    }
    if (key[0]) put_pair(b, "key", key);
    crypto_wipe(key, sizeof key);
    puts_(b, ",\"off\":[");
    JSON_EACH(j, json_get(j, o, "off"), t) {
        if (n == MCP_OFF_MAX) { snprintf(err, cap, "%s: at most %d tools can be switched off", title, MCP_OFF_MAX); return -1; }
        if (json_type(j, t) != J_STR || j->t[t].end - j->t[t].start > 128 || !json_str(j, t, tool, sizeof tool)) { snprintf(err, cap, "%s: that is not a tool", title); return -1; }
        if (n++) puts_(b, ",");
        put_json(b, tool);
    }
    puts_(b, "]}");
    return 0;
}
/* J's connections into B; where it has none ("connections" missing: the other settings were changed) the saved ones stay */
static int put_connections(struct buf *b, const struct json *j, char *err, size_t cap)
{
    int new = json_get(j, 0, "connections"), old = json_get(&conf, 0, "connections"), n = 0;
    if (new < 0) { if (old >= 0) { puts_(b, ",\"connections\":"); raw(b, &conf, old); } return 0; }
    puts_(b, ",\"connections\":[");
    JSON_EACH(j, new, o) {
        if (n == MCP_CONNS) { snprintf(err, cap, "at most %d connections", MCP_CONNS); return -1; }
        if (n++) puts_(b, ",");
        if (put_connection(b, j, o, err, cap)) return -1;
    }
    puts_(b, "]");
    return 0;
}

#define ZONE_SET "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/_+-"
static int colour_ok(const char *c) { return !c[0] || (c[0] == '#' && strlen(c) == 7 && strspn(c + 1, "0123456789abcdefABCDEF") == 6); }
/* The time zone, to root's main.sh as clock.c hands it Home Assistant's: here the browser knew it when it saved */
static void zone_tell(void)
{
    char zone[80], line[90], p[300];
    if (!direct_running() || !conf_str(0, "zone", "", zone, sizeof zone)[0]) return;
    state_path(p, sizeof p, "timezone"); snprintf(line, sizeof line, "%s\n", zone); statefile_write(p, 0644, line, strlen(line));
}
/* The live wake word of the settings beside the main one.  What was beside it before (Home Assistant's second) goes only for this */
static int word_at(const char *id)          /* core_lock held: its place in the list, -1 */
{
    const struct core_wake_word *w; int n = core_wake_words(&w);
    for (int i = 0; id[0] && i < n; i++) if (!strcmp(w[i].id, id)) return i;
    return -1;
}
static void wake_apply(void)
{
    char id[64] = ""; const struct core_wake_word *w; int act[CORE_WAKE_ACTIVE_MAX];
    JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) if (!id[0]) conf_str(live_of(r), "wake", "", id, sizeof id);
    pthread_mutex_lock(&core_lock);
    int k = word_at(id), had = live_word[0] != 0;
    live_word[0] = 0;
    if (core_wake_words(&w) && core_wake_active(act) > 0) {
        if (k >= 0 && k != act[0] && core_wake_max() > 1) { core_wake_set((int[]){ act[0], k }, 2); snprintf(live_word, sizeof live_word, "%s", id); }
        else if (had) core_wake_word(act[0]);
    }
    if (id[0] && !live_word[0]) fprintf(stderr, "direct: live: its wake word cannot be used beside the main one\n");
    pthread_mutex_unlock(&core_lock);
}

static void try_changed(use_id *old, int nold);
int direct_save(const char *text, char *err, size_t cap)
{
    struct json j = { 0 }; struct buf b = { 0 }, own = { 0 }; struct use u[USES]; use_id old[USES]; int nold; char p[300], sys[4096], v[64], rev[20], had[20]; int n = 0, nn = 0, wakes = 0, rc = -1; static char names[ROUTES_MAX * NAMES_MAX + 1][64];
    err[0] = 0;
    if (json_parse(&j, text, strlen(text)) || json_type(&j, 0) != J_OBJ) { json_free(&j); snprintf(err, cap, "not understood"); return -1; }
    pthread_mutex_lock(&save_lock);
    state_path(p, sizeof p, "direct.json");
    if (access(p, F_OK) || conf_load()) conf_free();       /* (it has the keys that stay) */
    /* A save says all of it, so it must have begun with what is saved now: else it would undo what another page changed */
    if (strcmp(conf_str(0, "rev", "", had, sizeof had), field(&j, 0, "rev", "", rev, sizeof rev))) {
        snprintf(err, cap, "these settings were changed on another page meanwhile, so nothing was saved"); rc = -2; goto out; }
    if (fresh_id(rev)) { snprintf(err, cap, "could not be saved: no random numbers"); goto out; }
    nold = uses(&conf, u);
    for (int i = 0; i < nold; i++) id_of(u[i], old[i]);
    static const char *const part[] = { "listen", "speak" }, *const who[] = { "Listening", "Speaking" }, *const extra[] = { "language", "voice" };
    puts_(&b, "{\"version\":1"); put_pair(&b, "rev", rev);
    if (json_get(&j, 0, "connections") >= 0 && json_get(&j, 0, "routes") < 0) {        /* these alone: all else stays as it is saved */
        for (int k = json_first(&conf, 0), o; k >= 0; k = json_next(&conf, 0, o)) {
            o = json_next(&conf, 0, k);
            if (!json_streq(&conf, k, "version") && !json_streq(&conf, k, "rev") && !json_streq(&conf, k, "connections")) { puts_(&b, ","); raw(&b, &conf, k); puts_(&b, ":"); raw(&b, &conf, o); }
        }
        n = json_len(&conf, json_get(&conf, 0, "routes"));
        if (put_connections(&b, &j, err, cap)) goto out;
        goto write;
    }
    for (int i = 0; i < 2; i++) {
        int o = json_get(&j, 0, part[i]);
        if (take(&j, o, extra[i], 1, v, sizeof v)) { snprintf(err, cap, "%s: that is not a %s", who[i], extra[i]); goto out; }
        puts_(&b, ",\""); puts_(&b, part[i]); puts_(&b, "\":{\"api\":\"openai\"");
        if (v[0]) put_pair(&b, extra[i], v);
        if (put_service(&b, &j, o, who[i], &own, err, cap)) goto out;
        if ((o = json_get(&j, o, "backup")) >= 0) {
            if (take(&j, o, extra[i], 1, v, sizeof v)) { snprintf(err, cap, "%s: that is not a %s", who[i], extra[i]); goto out; }
            puts_(&b, ",\"backup\":{\"api\":\"openai\"");
            if (v[0]) put_pair(&b, extra[i], v);
            if (put_service(&b, &j, o, who[i], &own, err, cap)) goto out;
            puts_(&b, "}");
        }
        puts_(&b, "}");
    }
    if (take(&j, 0, "zone", 1, v, sizeof v) || strspn(v, ZONE_SET) != strlen(v)) { snprintf(err, cap, "that is not a time zone"); goto out; }
    if (v[0]) put_pair(&b, "zone", v);
    if (take(&j, 0, "place", 0, sys, 100)) { snprintf(err, cap, "the town is too long"); goto out; }
    if (sys[0]) put_pair(&b, "place", sys);
    int ring = json_get(&j, 0, "ring");
    if (json_type(&j, ring) == J_OBJ) {
        char h[16], c[16];
        if (take(&j, ring, "home", 1, h, sizeof h) || take(&j, ring, "cloud", 1, c, sizeof c) || !colour_ok(h) || !colour_ok(c)) { snprintf(err, cap, "a colour is written like #00ff40"); goto out; }
        puts_(&b, ",\"ring\":{\"v\":1"); if (h[0]) put_pair(&b, "home", h);
        if (c[0]) put_pair(&b, "cloud", c);
        puts_(&b, "}");
    }
    int pt = json_get(&j, 0, "prompt");
    if (pt >= 0 && json_str(&j, pt, sys, sizeof sys)) {
        if (strlen(sys) >= sizeof sys - 4) { snprintf(err, cap, "the instructions are too long"); goto out; }
        if (sys[0]) put_pair(&b, "prompt", sys);
    }
    puts_(&b, ",\"routes\":[");
    JSON_EACH(&j, json_get(&j, 0, "routes"), r) {
        if (n == ROUTES_MAX) { snprintf(err, cap, "at most %d AIs", ROUTES_MAX); goto out; }
        if (n++) puts_(&b, ",");
        if (put_route(&b, &j, r, &own, names, &nn, &wakes, err, cap)) goto out;
    }
    puts_(&b, "]");
    put_keys(&b, &j, &own);
    if (put_connections(&b, &j, err, cap)) goto out;
write:
    puts_(&b, "}\n");
    if (b.bad) { snprintf(err, cap, "out of memory"); goto out; }
    if (statefile_write(p, 0600, b.p, b.n)) { snprintf(err, cap, "could not be saved: %s", strerror(errno)); goto out; }
    fprintf(stderr, "direct: settings saved, %d AI%s\n", n, n == 1 ? "" : "s");
    pthread_mutex_lock(&note_lock); note.what = T_NONE; pthread_mutex_unlock(&note_lock);      /* it may be what was just put right */
    if (!conf_load()) { try_changed(old, nold); zone_tell(); if (direct_running()) { mcp_fresh(&conf); wake_apply(); } }
    rc = 0;
out:
    conf_free();
    pthread_mutex_unlock(&save_lock);
    json_free(&j);
    if (b.p) crypto_wipe(b.p, b.n);
    if (own.p) crypto_wipe(own.p, own.n);
    buf_free(&b); buf_free(&own);
    return rc;
}

/* Tests, asked for on the page or after a save: without the speaker, the microphones or the memory of a conversation */

static int count(void *arg, const void *d, size_t n) { (void)d; *(size_t *)arg += n; return 0; }
/* Before the first switch to this mode nobody may have set the clock, and then no certificate is valid yet */
static void clock_wait(void)
{
    if (clock_synced()) return;
    sntp_enabled(1);
    for (int i = 0; i < 150 && !clock_synced(); i++) usleep(100000);
}
static enum trouble try_one(struct use u)
{
    enum trouble t = T_ODD; size_t bytes = 0;
    if (!strcmp(u.as, "listen")) {
        char text[300]; int16_t *pcm = calloc(RATE, sizeof *pcm);       /* a second of silence: whether it answers, not what it hears */
        if (pcm) t = transcribe(u.o, pcm, RATE, text, sizeof text);
        free(pcm);
    } else if (!strcmp(u.as, "speak")) {
        t = voice_it(u.o, "Hello.", count, &bytes);
        if (!t && bytes < TTS_RATE / 10) t = T_ODD;
    } else if (!strcmp(u.as, "live")) {
        struct live_fault f;
        if (direct_running()) mcp_fresh(&conf);         /* with all that a conversation is given */
        t = live_with(u.o, NULL, NULL, 0, 1, &f) ? live_trouble(&f) : T_NONE;
    } else {
        struct buf did = { 0 };
        free(think(u.o, "Say hello in one short sentence.", 0, &did, &t)); buf_free(&did);
    }
    return t;
}
/* the first of WANTED, by the settings as they are now: it may be in them no longer */
static void try_next(void)
{
    struct timespec a, b; struct use u[USES]; use_id want, id; char who[80]; int n = conf_load() ? 0 : uses(&conf, u), i = 0;
    pthread_mutex_lock(&tried_lock); memcpy(want, wanted[0], sizeof want); pthread_mutex_unlock(&tried_lock);
    while (i < n && (id_of(u[i], id), memcmp(id, want, sizeof id))) i++;
    if (i < n) {
        said[0] = 0;
        clock_gettime(CLOCK_MONOTONIC, &a); enum trouble t = try_one(u[i]); clock_gettime(CLOCK_MONOTONIC, &b);
        did_go(u[i], t, (long)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000));
        if (!t) {                           /* the last trouble was its own: over */
            if (!strcmp(u[i].as, "listen") || !strcmp(u[i].as, "speak")) snprintf(who, sizeof who, "%s", u[i].as[0] == 'l' ? "Listening" : "Speaking");
            else conf_str(u[i].o, "title", "that AI", who, sizeof who);
            pthread_mutex_lock(&note_lock); if (!strcmp(note.who, who)) note.what = T_NONE; pthread_mutex_unlock(&note_lock);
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
static void try_changed(use_id *old, int nold)
{
    struct use u[USES]; int n = uses(&conf, u); char v[KEY_MAX]; use_id id;
    for (int i = 0; i < n; i++) {
        id_of(u[i], id);
        if (id_in(old, nold, id) >= 0 || (!conf_str(u[i].o, "url", "", v, sizeof v)[0] && !service_key(u[i].o, v, sizeof v)[0]) || (!strcmp(u[i].as, "live") && live_of(u[i].o) < 0)) continue;
        pthread_mutex_lock(&tried_lock); int k = tried_at(id), works = k >= 0 && !tried[k].what; pthread_mutex_unlock(&tried_lock);
        if (!works) want(id);
    }
    crypto_wipe(v, sizeof v);
}
int direct_try(const char *what)
{
    use_id id; int rc = conf_load(), link = !strncmp(what, "connection-", 11), e = rc || link ? -1 : entry(what);
    if (link) rc = rc ? -1 : mcp_try(&conf, atoi(what + 11));
    else if (e < 0) rc = -1;
    else { id_of((struct use){ !strncmp(what, "live-", 5) ? "live" : !strncmp(what, "listen", 6) ? "listen" : !strncmp(what, "speak", 5) ? "speak" : "ai", e }, id); rc = want(id); }
    conf_free();
    return rc;
}

int direct_speech(const char *where)
{
    char p[300], w[16];
    if (strcmp(where, "home") && strcmp(where, "cloud") && strcmp(where, "saved")) return -1;
    state_path(p, sizeof p, "speech"); snprintf(w, sizeof w, "%s\n", where);
    return statefile_write(p, 0644, w, strlen(w)) ? -1 : 0;
}

/* The wake word: Home Assistant's select picks it in the other modes, here the page does */
int direct_wake(const char *id)
{
    pthread_mutex_lock(&core_lock);
    int i = word_at(id), k = word_at(live_word), rc = i < 0 ? -1 : i == k ? -2 : 0;
    if (!rc) { if (k >= 0) core_wake_set((int[]){ i, k }, 2); else core_wake_word(i); }
    pthread_mutex_unlock(&core_lock);
    return rc;
}
static void status_wake(struct buf *b)
{
    const struct core_wake_word *w; int act[CORE_WAKE_ACTIVE_MAX];
    pthread_mutex_lock(&core_lock);
    int n = core_wake_words(&w), k = n ? core_wake_active(act) : 0;
    puts_(b, ",\"wake\":[");
    for (int i = 0; i < n; i++) {
        puts_(b, i ? ",{\"id\":" : "{\"id\":"); put_json(b, w[i].id); put_pair(b, "name", w[i].name);
        int live = live_word[0] && !strcmp(w[i].id, live_word);     /* (it is no word for a question) */
        puts_(b, !live && ((k > 0 && act[0] == i) || (k > 1 && act[1] == i)) ? ",\"on\":true" : ",\"on\":false"); puts_(b, live ? ",\"live\":true}" : "}");
    }
    pthread_mutex_unlock(&core_lock);
    puts_(b, "]");
}

int direct_connect(int direct)
{
    char p[300]; const char *v = direct ? "direct\n" : "home-assistant\n";
    if (direct) {
        int ok = !conf_load() && json_first(&conf, json_get(&conf, 0, "routes")) >= 0;
        conf_free();
        if (!ok) return -2;
    }
    if (!direct) {                          /* Home Assistant has an assistant for each of two wake words: not for this one */
        int act[CORE_WAKE_ACTIVE_MAX];
        pthread_mutex_lock(&core_lock);
        if (live_word[0] && core_wake_active(act) > 1) core_wake_word(act[0]);
        live_word[0] = 0;
        pthread_mutex_unlock(&core_lock);
    }
    state_path(p, sizeof p, "connect");
    if (statefile_write(p, 0666, v, strlen(v))) return -1;
    state_path(p, sizeof p, "restart");     /* root's main.sh starts hassmic again, and reads state/connect then */
    return statefile_write(p, 0666, "connection\n", 11) ? -1 : 0;
}

/* "tried": how U did last, null while nobody knows */
static void status_tried(struct buf *b, const char *key, struct use u)
{
    use_id id; char v[60]; id_of(u, id);
    puts_(b, ",\""); puts_(b, key); puts_(b, "\":");
    pthread_mutex_lock(&tried_lock);
    int i = tried_at(id);
    if (id_in(wanted, nwanted, id) >= 0) puts_(b, "{\"what\":\"trying\"}");
    else if (i < 0) puts_(b, "null");
    else { snprintf(v, sizeof v, "{\"ms\":%ld", tried[i].ms); puts_(b, v); put_pair(b, "what", troubles[tried[i].what].id); put_pair(b, "said", tried[i].said); puts_(b, "}"); }
    pthread_mutex_unlock(&tried_lock);
}
static void status_service(struct buf *b, struct use u)
{
    int o = u.o;
    static const char *const f[] = { "title", "api", "url", "model", "effort", "language", "voice" }; char v[KEY_MAX], url[256];
    puts_(b, "{\"has_key\":"); puts_(b, service_key(o, v, sizeof v)[0] ? "true" : "false");
    crypto_wipe(v, sizeof v);
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) if (conf_str(o, f[i], "", v, sizeof v)[0]) put_pair(b, f[i], v);
    put_pair(b, "goes_to", service_url(&conf, o, url, sizeof url));
    if (own_label(o, v, sizeof v)[0]) put_pair(b, "own", v);
    status_tried(b, "tried", u);
}
char *direct_status(void)
{
    struct buf b = { 0 }; char p[300], v[4096]; int n = 0;
    state_path(p, sizeof p, "direct.json");
    if (access(p, F_OK) || conf_load()) conf_free();
    puts_(&b, "{\"direct\":"); puts_(&b, direct_running() ? "true" : "false");
    put_pair(&b, "usual_prompt", prompt);
    int any = conf.t != NULL;
    put_pair(&b, "rev", any ? conf_str(0, "rev", "", v, sizeof v) : "");
    put_pair(&b, "prompt", any ? conf_str(0, "prompt", "", v, sizeof v) : "");
    put_pair(&b, "zone", any ? conf_str(0, "zone", "", v, sizeof v) : ""); put_pair(&b, "place", any ? conf_str(0, "place", "", v, sizeof v) : "");
    int ring = any ? json_get(&conf, 0, "ring") : -1;
    puts_(&b, ",\"ring\":"); if (ring < 0) puts_(&b, "null"); else { puts_(&b, "{\"v\":1"); put_pair(&b, "home", conf_str(ring, "home", "", v, sizeof v)); put_pair(&b, "cloud", conf_str(ring, "cloud", "", v, sizeof v)); puts_(&b, "}"); }
    put_pair(&b, "wish", speech_wish() == 1 ? "home" : speech_wish() == 0 ? "cloud" : "");
    for (int i = 0; i < 2; i++) {
        int o = any ? json_get(&conf, 0, parts[i]) : -1, k = any ? json_get(&conf, o, "backup") : -1;
        puts_(&b, i ? ",\"speak\":" : ",\"listen\":"); status_service(&b, (struct use){ parts[i], o }); puts_(&b, at_home(o) ? ",\"home\":true" : ",\"home\":false");
        if (k >= 0) { puts_(&b, ",\"backup\":"); status_service(&b, (struct use){ parts[i], k }); puts_(&b, at_home(k) ? ",\"home\":true}" : ",\"home\":false}"); }
        puts_(&b, "}");
    }
    puts_(&b, ",\"usual\":{\"listen\":\"" HEAR_MODEL "\",\"speak\":\"" SAY_MODEL "\",\"voice\":\"" SAY_VOICE "\"}");
    /* where the next request's speech goes, a service that is down now left out: as service_of() will choose */
    for (int i = 0; i < 2; i++) { int x; put_pair(&b, i ? "speaks" : "hears", any ? at_home(service_of(i, &x)) ? "home" : "cloud" : ""); }
    puts_(&b, ",\"timers\":"); tools_items(&b); status_wake(&b);
    puts_(&b, ",\"routes\":[");
    if (any) JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) {
        int k = 0;
        if (n++) puts_(&b, ",");
        status_service(&b, (struct use){ "ai", r });
        if (json_get(&conf, r, "live") >= 0) { puts_(&b, ",\"live\":"); raw(&b, &conf, json_get(&conf, r, "live")); status_tried(&b, "live_tried", (struct use){ "live", r }); }
        puts_(&b, ",\"names\":[");
        JSON_EACH(&conf, json_get(&conf, r, "names"), t) if (json_str(&conf, t, v, 64)) { if (k++) puts_(&b, ","); put_json(&b, v); }
        puts_(&b, "]}");
    }
    puts_(&b, "],\"live_services\":"); live_services(&b);
    puts_(&b, ",\"connections\":"); mcp_status(&conf, &b);
    puts_(&b, ",\"trouble\":");
    pthread_mutex_lock(&note_lock);
    if (note.what == T_NONE) puts_(&b, "null");
    else {
        snprintf(v, sizeof v, "{\"ago_s\":%ld", (long)(mono() - note.at)); puts_(&b, v);
        put_pair(&b, "what", troubles[note.what].id); put_pair(&b, "who", note.who); put_pair(&b, "said", note.said); puts_(&b, "}");
    }
    pthread_mutex_unlock(&note_lock);
    puts_(&b, "}");
    conf_free();
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

void direct_start(void)
{
    atomic_store(&running, 1);
    pthread_t t; int16_t *copy = malloc(REQUEST_S * RATE * 2);
    mic = malloc(REQUEST_S * RATE * 2);
    if (!mic || !copy || pthread_create(&t, NULL, worker, copy)) { fprintf(stderr, "direct: not available\n"); return; }
    pthread_detach(t);
    if (!conf_load()) { zone_tell(); mcp_fresh(&conf); wake_apply(); }        /* (said at once what is wrong with it) */
    conf_free();
    tools_start(&(struct tool_hooks){ say_later, speech_choice });
    sense_start(say_later);
    radio_begin();
    pthread_mutex_lock(&core_lock);
    sntp_enabled(1);                        /* no Home Assistant gives the time, and certificates need it */
    core_link(1, 1);                        /* the way in main.c starts runs: there is always someone to ask */
    pthread_mutex_unlock(&core_lock);
}

/* Nobody connects to this mode: the port is there because main.c's loop listens on one */
static void serve(int fd) { (void)fd; }

/* The Echo network (arb.c) starts only for a protocol that has this.  Nobody here carries its key: Echos join by the
 * pairing gesture */
static int arb_send(const char *node, const char *network, const char *key) { (void)node; (void)network; (void)key; return -1; }

static void print_mdns(void)                /* the settings page, for a browser that looks, and the player for Music Assistant */
{
    char ss[512] = "";
    if (core_sendspin_port) sendspin_mdns(core_sendspin_port, ss, sizeof ss);
    printf("<?xml version=\"1.0\" standalone='no'?>\n<!DOCTYPE service-group SYSTEM \"avahi-service.dtd\">\n"
           "<service-group>\n  <name replace-wildcards=\"yes\">%s %%h</name>\n"
           "  <service><type>_http._tcp</type><port>%d</port></service>\n%s</service-group>\n", core_name, core_web_port, ss);
}

const struct proto proto_direct = { .id = "direct", .port = 26055, .timeout_s = 2 * QUESTION_S, .serve = serve, .start = start, .audio = audio, .stop = drop,
                                    .cancel = drop, .end = end, .sound = sense_heard, .arb_send = arb_send, .print_mdns = print_mdns };
