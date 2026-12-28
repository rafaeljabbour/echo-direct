/* Internet radio in direct mode: "play some jazz radio", "play CBC Radio One".  No account, no computer.
 *
 * Stations come from Radio Browser (api.radio-browser.info), a free directory that volunteers run on several servers.
 * It gets the words searched for, a country to look in first, and which station was started (it counts how often each
 * is, which is what its order by popularity is made of).  The station itself sees the Echo's address, as any listener's.
 * direct_player.c plays them.  The AIs' tool and the page's card here are also those of podcasts (direct_podcast.c) and of sounds to sleep by
 * (direct_noise.c).
 *
 * F.lock is a leaf.  All that comes from the network is a stranger's: lengths checked, buffers bounded. */
#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include "a2dp_codec.h"
#include "clock.h"
#include "direct_match.h"
#include "direct_noise.h"
#include "direct_player.h"
#include "direct_podcast.h"
#include "direct_radio.h"
#include "direct_state.h"
#include "duck.h"
#include "http.h"
#include "statefile.h"
#include "../third_party/monocypher.h"

#define AGENT "hassmic"                     /* (they ask for the app's name; nothing about whose Echo it is) */
#define LIST_MAX 12                         /* stations a search keeps */
#define FAVS_MAX 30

static struct {
    pthread_mutex_t lock;
    struct tune fav[FAVS_MAX], last; int nfav;
    struct { struct tune s[LIST_MAX]; int n, busy, seq; char words[80], why[160]; } page;       /* the page's search */
} F = { .lock = PTHREAD_MUTEX_INITIALIZER };
static pthread_mutex_t save_lock = PTHREAD_MUTEX_INITIALIZER;      /* before F.lock */

static const char *test_directory(void) { const char *e = getenv("HASSMIC_RADIO_DIRECTORY"); return e && *e ? e : NULL; }     /* tests/fake_direct_radio.py: servers on this machine */

/* ---------------------------------------------------------------- the favourites and the last station, kept */

static void put_station(struct buf *b, const struct tune *s, int all)
{
    puts_(b, "{\"id\":"); put_json(b, s->id); puts_(b, ",\"name\":"); put_json(b, s->name);
    if (s->own[0]) { puts_(b, ",\"own\":"); put_json(b, s->own); }
    if (all) { puts_(b, ",\"url\":"); put_json(b, s->url); }
    putf(b, ",\"country\":\"%s\",\"codec\":\"%s\",\"kbps\":%d}", s->cc, s->codec, s->kbps);
}
static int uuid(const char *s) { return strlen(s) == 36 && strspn(s, "0123456789abcdefABCDEF-") == 36; }
static void one_line(char *s) { for (char *c = s; *c; c++) if ((unsigned char)*c < 0x20 || *c == 0x7f) *c = ' '; size_t n = strlen(s), i = strspn(s, " "); memmove(s, s + i, n - i + 1); for (n = strlen(s); n && s[n - 1] == ' '; ) s[--n] = 0; }
static int get_station(const struct json *j, int t, struct tune *s)
{
    memset(s, 0, sizeof *s);
    json_str(j, json_get(j, t, "id"), s->id, sizeof s->id); json_str(j, json_get(j, t, "name"), s->name, sizeof s->name); json_str(j, json_get(j, t, "own"), s->own, sizeof s->own);
    json_str(j, json_get(j, t, "url"), s->url, sizeof s->url); json_str(j, json_get(j, t, "country"), s->cc, sizeof s->cc); json_str(j, json_get(j, t, "codec"), s->codec, sizeof s->codec);
    s->kbps = (int)json_int(j, json_get(j, t, "kbps"), 0);
    return uuid(s->id) && s->name[0] && s->url[0];
}
static void save(void)
{
    struct buf b = { 0 }; char p[300]; static char *was; static size_t nwas;     /* save_lock; flash: only when it changed */
    pthread_mutex_lock(&save_lock);
    pthread_mutex_lock(&F.lock);
    puts_(&b, "{\"favourites\":[");
    for (int i = 0; i < F.nfav; i++) { puts_(&b, i ? ",\n" : "\n"); put_station(&b, &F.fav[i], 1); }
    puts_(&b, "],\n\"last\":"); if (F.last.id[0]) put_station(&b, &F.last, 1); else puts_(&b, "null");
    puts_(&b, "}\n");
    pthread_mutex_unlock(&F.lock);
    state_path(p, sizeof p, "direct-radio.json");
    if (b.bad || (was && nwas == b.n && !memcmp(was, b.p, b.n))) buf_free(&b);
    else if (statefile_write(p, 0600, b.p, b.n)) { fprintf(stderr, "radio: favourites not saved: %s\n", strerror(errno)); buf_free(&b); }
    else { free(was); was = b.p; nwas = b.n; }
    pthread_mutex_unlock(&save_lock);
}
static void load(void)
{
    size_t n; char *t = state_read("direct-radio.json", &n); struct json j = { 0 };
    if (t && !json_parse(&j, t, n)) {
        JSON_EACH(&j, json_get(&j, 0, "favourites"), k) if (F.nfav < FAVS_MAX && get_station(&j, k, &F.fav[F.nfav])) F.nfav++;
        if (!get_station(&j, json_get(&j, 0, "last"), &F.last)) memset(&F.last, 0, sizeof F.last);
    }
    json_free(&j); free(t);
}

/* where the Echo is, for stations near by: the town and the country of the time zone, both from the AI page (direct.json) */
void radio_home(char cc[3], char *town, size_t cap)
{
    size_t n; char *t = state_read("direct.json", &n), zone[80] = ""; struct json j = { 0 };
    cc[0] = town[0] = 0;
    if (t && !json_parse(&j, t, n)) { json_str(&j, json_get(&j, 0, "zone"), zone, sizeof zone); json_str(&j, json_get(&j, 0, "place"), town, cap); }
    json_free(&j);
    if (t) crypto_wipe(t, n);           /* (the AIs' keys are in it) */
    free(t);
    town[strcspn(town, ",")] = 0;
    if (zone[0]) clock_zone_country(zone, cc);
}

/* ---------------------------------------------------------------- the directory */

#define SUFFIX ".api.radio-browser.info"
/* Its servers, as it asks to find them: the addresses behind all.api..., each one's name looked up again.  A name only
 * counts inside that domain, and its certificate is checked against it.  In no fixed order: the load is spread */
static int servers(char out[][80], int max)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static char known[3][80]; static int n; static time_t at;
    const char *e = test_directory(); int k = 0; struct timespec now;
    if (e) {
        for (; *e && k < max; k++) { size_t l = strcspn(e, ","); snprintf(out[k], 80, "%.*s", (int)l, e); e += l; e += *e == ','; }
        return k;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    pthread_mutex_lock(&m);
    if (!n || now.tv_sec - at > 86400) {
        struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *ai = NULL; n = 0;
        if (!getaddrinfo("all" SUFFIX, "443", &hints, &ai)) {
            int skip = (int)(now.tv_nsec / 1000 % 3), looked = 0;
            for (struct addrinfo *a = ai; a && n < 3 && looked < 5; a = a->ai_next) {
                char h[80]; size_t l;
                if (skip-- > 0 && a->ai_next) continue;
                looked++;
                if (getnameinfo(a->ai_addr, a->ai_addrlen, h, sizeof h, NULL, 0, NI_NAMEREQD) || (l = strlen(h)) <= sizeof SUFFIX - 1 || strcasecmp(h + l - (sizeof SUFFIX - 1), SUFFIX)) continue;
                if (strspn(h, "abcdefghijklmnopqrstuvwxyz0123456789.-") != l) continue;
                int dup = 0; for (int i = 0; i < n; i++) dup |= !strcmp(known[i] + 8, h);
                if (!dup && l < 60) snprintf(known[n++], 80, "https://%.60s", h);
            }
            freeaddrinfo(ai);
        }
        at = now.tv_sec;
    }
    for (int i = 0; i < n && k < max; i++) snprintf(out[k++], 80, "%s", known[(i + now.tv_nsec / 1000 % n) % n]);
    pthread_mutex_unlock(&m);
    if (k < max) snprintf(out[k++], 80, "https://all" SUFFIX);       /* (its certificate names that too) */
    return k;
}

/* GET PATH from one of the servers, the next one when one does not answer: 0 and the answer in O and J */
static int ask(const char *path, const struct limit *l, struct buf *o, struct json *j)
{
    char base[4][80], url[1200], err[200] = "no server"; int n = servers(base, 4);
    for (int i = 0; i < n && !limit_stopped(l); i++) {
        if (l->end - limit_now() < 500) break;
        snprintf(url, sizeof url, "%s%s", base[i], path); o->n = 0;
        struct http r = { .url = url, .agent = AGENT, .redirects = 2, .redirect_https = !test_directory(), .verify = 1, .connect_s = 4, .total_s = limit_s(limit_end(l, 7000)), .stop = l->stop, .data = buf_data, .arg = o };
        int rc = http_run(&r, err, sizeof err);
        if (!rc && r.status == 200 && o->n && !o->bad && !json_parse(j, o->p, o->n)) return 0;
        if (!rc) snprintf(err, sizeof err, "HTTP %d", r.status);
        json_free(j); memset(j, 0, sizeof *j);
    }
    fprintf(stderr, "radio: the directory cannot be reached: %s\n", err);
    return -1;
}
/* A station gave its first sound: it is the last one played, and the directory, which counts how often each is started
 * (once a day and listener), hears of it once a day.  A thread of its own: the flash and the network take their time */
static void *began_thread(void *arg)
{
    static struct { char id[40]; long long at; } told[8]; static int next;
    char id[40], base[4][80], url[200], err[100]; struct buf o = { 0 }; int known = 0;
    snprintf(id, sizeof id, "%s", (char *)arg); free(arg);
    save();
    pthread_mutex_lock(&F.lock);
    for (int i = 0; i < 8; i++) known |= !strcmp(told[i].id, id) && limit_now() - told[i].at < 86400000LL;
    if (!known) { memcpy(told[next].id, id, sizeof id); told[next].at = limit_now(); next = (next + 1) % 8; }
    pthread_mutex_unlock(&F.lock);
    int n = known ? 0 : servers(base, 4);
    for (int i = 0; i < n && i < 2; i++) {
        snprintf(url, sizeof url, "%.79s/json/url/%s", base[i], id); o.n = 0;
        struct http r = { .url = url, .agent = AGENT, .verify = 1, .connect_s = 5, .total_s = 10, .data = buf_data, .arg = &o };
        if (!http_run(&r, err, sizeof err) && r.status == 200) break;
    }
    buf_free(&o);
    return NULL;
}
static void began(const struct tune *t)
{
    pthread_t th; char *id = strdup(t->id);
    pthread_mutex_lock(&F.lock); F.last = *t; pthread_mutex_unlock(&F.lock);
    if (!id) return;
    if (pthread_create(&th, NULL, began_thread, id)) free(id); else pthread_detach(th);
}
static const struct tune_source source = { .live = 1, .began = began }, waking = { .live = 1, .wakes = 1, .began = began };

/* ---------------------------------------------------------------- finding a station */

/* words that say "a station" and not which */
static const char *const fillers[] = { "radio", "station", "stations", "music", "some", "the", "a", "an", "any", "live", "online", "internet", "channel", "fm", "am", "play", "of", "from", "in", "my",
    "favourite", "favourites", "favorite", "favorites", NULL };

struct want { struct said s; int genre, place; char cc[3], town[60]; };
static void want_of(struct want *w, const char *words, const char *kind)
{
    memset(w, 0, sizeof *w); said_of(&w->s, words, fillers);
    w->genre = !strcmp(kind, "genre"); w->place = !strcmp(kind, "place");
}

struct hit { struct tune s; int score, words; };
#define HITS_MAX 100
struct found { struct hit h[HITS_MAX]; int n, whole; };      /* whole: one has every word asked for */

static int playable(const char *codec) { return !strcasecmp(codec, "MP3") || ((!strcasecmp(codec, "AAC") || !strcasecmp(codec, "AAC+")) && aac_stream_usable()); }
static void take(struct found *f, const struct want *w, const struct json *j)
{
    JSON_EACH(j, 0, k) {
        struct hit h; char name[160], tight[160], other[240], tags[200], state[60], ot[240]; int in_name = 0;
        if (f->n == HITS_MAX) return;
        memset(&h, 0, sizeof h);
        struct tune *s = &h.s;
        json_str(j, json_get(j, k, "stationuuid"), s->id, sizeof s->id); json_str(j, json_get(j, k, "name"), s->name, sizeof s->name); one_line(s->name);
        json_str(j, json_get(j, k, "codec"), s->codec, sizeof s->codec); json_str(j, json_get(j, k, "countrycode"), s->cc, sizeof s->cc);
        /* an HLS station's own address: where that led once is often one listener's, for a day */
        const int hls = json_int(j, json_get(j, k, "hls"), 0) != 0;
        int u = json_get(j, k, hls ? "url" : "url_resolved"); struct jtok *t = u >= 0 ? &j->t[u] : NULL;
        if (!t || t->end - t->start < 8) u = json_get(j, k, "url"), t = u >= 0 ? &j->t[u] : NULL;
        if (!t || t->end - t->start >= (int)sizeof s->url || !json_str(j, u, s->url, sizeof s->url)) continue;
        if (!uuid(s->id) || !s->name[0] || !playable(s->codec) || (hls && !aac_stream_usable()) || !json_bool(j, json_get(j, k, "lastcheckok"), 1)) continue;
        if (strncmp(s->url, "http://", 7) && strncmp(s->url, "https://", 8)) continue;
        if (strspn(s->cc, "ABCDEFGHIJKLMNOPQRSTUVWXYZ") != 2) s->cc[0] = 0;
        for (char *c = s->codec; *c; c++) if (!isalnum((unsigned char)*c) && *c != '+') *c = 0;
        long long clicks = json_int(j, json_get(j, k, "clickcount"), 0); s->kbps = (int)json_int(j, json_get(j, k, "bitrate"), 0);
        int dup = 0; for (int i = 0; i < f->n && !dup; i++) dup = !strcmp(f->h[i].s.url, s->url) || !strcmp(f->h[i].s.id, s->id);
        if (dup) continue;
        json_str(j, json_get(j, k, "tags"), tags, sizeof tags); json_str(j, json_get(j, k, "state"), state, sizeof state);
        fold(s->name, name, sizeof name); snprintf(tight, sizeof tight, "%s", name); squeeze(tight);
        snprintf(ot, sizeof ot, "%.60s %.170s", state, tags); fold(ot, other, sizeof other); snprintf(ot, sizeof ot, "%s", other); squeeze(ot);
        for (int i = 0; i < w->s.n; i++) { int a = has_word(name, tight, w->s.word[i]); in_name += a; h.words += a || has_word(other, ot, w->s.word[i]); }
        /* the words first, then where it is, then how many listen to it */
        h.score = 60 * h.words / w->s.n;
        if (!w->genre) h.score += 30 * in_name / w->s.n + (!strcmp(tight, w->s.tight) ? 40 : !strncmp(tight, w->s.tight, strlen(w->s.tight)) ? 15 : 0);
        if (w->cc[0] && !strcmp(w->cc, s->cc)) h.score += 14;
        if (w->town[0] && (strstr(name, w->town) || strstr(other, w->town))) h.score += 12;
        for (; clicks > 0 && h.score < 1000; clicks /= 2) h.score += 3;
        if (s->kbps > 256) h.score -= 8;                    /* a lot of Wi-Fi for what the Echo's speaker gives */
        if (s->kbps && s->kbps < 48) h.score -= 6;
        f->h[f->n++] = h;
        if (h.words == w->s.n) f->whole = 1;
    }
}
static int query(struct found *f, const struct want *w, const char *by, const char *words, const char *cc, const struct limit *l)
{
    struct buf p = { 0 }, o = { 0 }; struct json j = { 0 };
    putf(&p, "/json/stations/search?limit=60&hidebroken=true&order=clickcount&reverse=true&%s=", by); url_word(&p, words);
    if (cc && cc[0]) putf(&p, "&countrycode=%s", cc);
    int rc = p.bad || !p.p ? -1 : ask(p.p, l, &o, &j);
    if (!rc) take(f, w, &j);
    json_free(&j); buf_free(&o); buf_free(&p);
    return rc;
}
static int better(const void *a, const void *b) { const struct hit *x = a, *y = b; return y->score != x->score ? y->score - x->score : strcmp(x->s.id, y->s.id); }

/* The stations WORDS mean, the best first, into OUT: how many; -1 the directory could not be asked.  KIND: "name",
 * "genre", "place" or "" not known.  CC: the country that was named, "" none: then the Echo's own counts more */
static int find(const char *words, const char *kind, const char *cc, struct tune *out, int max, const struct limit *question)
{
    struct want *w = malloc(sizeof *w); struct found *f = calloc(1, sizeof *f); char t[100], town[60], sig[100] = ""; int bad = 0, asked = 0, n = -1;
    struct limit l = { question ? question->stop : NULL, limit_end(question, 12000) };
    if (!w || !f) goto out;
    want_of(w, words, kind); radio_home(w->cc, town, sizeof town); fold(town, w->town, sizeof w->town);
    if (cc[0]) snprintf(w->cc, sizeof w->cc, "%s", cc);
    if (!w->s.n) { n = 0; goto out; }
    snprintf(t, sizeof t, "%.99s", words); one_line(t); for (char *c = t; *c; c++) *c = (char)tolower((unsigned char)*c);
    for (int i = 0; i < w->s.n; i++) { size_t l = strlen(sig); snprintf(sig + l, sizeof sig - l, "%s%s", l ? " " : "", w->s.word[i]); }     /* without the fillers */
#define ASK(by, what, where) (asked++, bad += query(f, w, by, what, where, &l) != 0)
    if (w->genre) {                                     /* near by first, then everywhere */
        if (w->cc[0]) ASK("tag", sig, w->cc);
        if (!cc[0] && f->n < 5) ASK("tag", sig, "");
        if (!f->whole) ASK("name", sig, cc);
    } else if (w->place) {
        ASK("state", sig, cc);
        ASK("name", sig, cc);
    } else {
        ASK("name", t, cc);
        if (f->n > 30 && !cc[0] && w->cc[0]) ASK("name", t, w->cc);       /* a common word: the popular ones elsewhere filled the list */
        /* "CBC Radio One" is listed as "CBC Radio 1" as well; the name has fewer words than were said ("... Toronto") */
        if (!f->whole && strcmp(t, w->s.q)) ASK("name", w->s.q, cc);
        if (!f->whole && strcmp(sig, w->s.q)) ASK("name", sig, cc);
        for (char *sp; !f->whole && asked < 6 && (sp = strrchr(t, ' ')); ) {
            char left[100]; struct want v; *sp = 0; fold(t, left, sizeof left); want_of(&v, left, "");
            if (!v.s.n || filler(v.s.word[0], fillers) || strlen(v.s.word[0]) < 2) break;
            ASK("name", t, cc);
        }
        if (!kind[0] && (!f->whole || f->n < 5)) { if (w->cc[0]) ASK("tag", sig, w->cc); if (!cc[0]) ASK("tag", sig, ""); }
        if (!f->n) ASK("state", sig, cc);
    }
#undef ASK
    if (bad && !f->n) goto out;
    qsort(f->h, (size_t)f->n, sizeof *f->h, better);
    n = 0;
    for (int i = 0; i < f->n && n < max; i++) if (f->h[i].words * 2 >= w->s.n) out[n++] = f->h[i].s;      /* (half of the words at least) */
out:
    free(w); free(f);
    return n;
}

/* a favourite that W names: by its owner's name for it or the station's.  F.lock held; -1 none */
static int fav_named(const char *words)
{
    struct want w; int best = -1, most = 0; want_of(&w, words, "");
    for (int i = 0; i < F.nfav; i++) for (int own = 0; own < 2; own++) {
        char n[160], t[160]; int k = 0; fold(own ? F.fav[i].own : F.fav[i].name, n, sizeof n); snprintf(t, sizeof t, "%s", n); squeeze(t);
        if (!t[0]) continue;
        for (int x = 0; x < w.s.n; x++) k += has_word(n, t, w.s.word[x]);
        if (k == w.s.n && k) k = !strcmp(t, w.s.tight) ? 100 : own ? 50 : 10;       /* every word of it */
        else k = 0;
        if (k > most) { most = k; best = i; }
    }
    return best;
}
int radio_names(struct buf *b)
{
    pthread_mutex_lock(&F.lock);
    for (int i = 0; i < F.nfav; i++) { if (i) puts_(b, ","); put_json(b, F.fav[i].own[0] ? F.fav[i].own : F.fav[i].name); }
    int n = F.nfav; pthread_mutex_unlock(&F.lock);
    return n;
}
/* a favourite whose address moved: asked for by its id.  1: it has another now */
static int refreshed(struct tune *s, const struct limit *l)
{
    char p[120]; struct buf o = { 0 }; struct json j = { 0 }; struct want w; struct found *f = calloc(1, sizeof *f); int moved = 0;
    snprintf(p, sizeof p, "/json/stations/byuuid?uuids=%s", s->id); want_of(&w, s->name, "");
    if (f && w.s.n && !ask(p, &(struct limit){ l ? l->stop : NULL, limit_end(l, 6000) }, &o, &j)) take(f, &w, &j);
    if (f && f->n && strcmp(f->h[0].s.url, s->url)) {
        moved = 1; memcpy(s->url, f->h[0].s.url, sizeof s->url);
        pthread_mutex_lock(&F.lock); for (int i = 0; i < F.nfav; i++) if (!strcmp(F.fav[i].id, s->id)) memcpy(F.fav[i].url, s->url, sizeof s->url); pthread_mutex_unlock(&F.lock);
    }
    json_free(&j); buf_free(&o); free(f);
    return moved;
}
/* a station by itself that player_start() began: 1 it plays, 0 not known yet, -1 not (WHY) */
static int settled_one(const struct tune_source *of, struct tune *s, const struct limit *l, char *why, size_t cap)
{
    int r = player_settled(9000, l, s, why, cap);
    if (r < 0 && refreshed(s, l)) { player_start(of, s, 1, 0); r = player_settled(9000, l, s, why, cap); }
    return r;
}

/* ---------------------------------------------------------------- the AIs' tool */

static int station_on(const struct player_now *n) { return n->has && (n->of == &source || n->of == &waking); }
static void told(struct tool_call *c, int r, const struct tune *s, const char *why, int asked)      /* ASKED: S is the very one that was named */
{
    char t[260]; struct buf *const b = c->b;
    if (r < 0) { snprintf(t, sizeof t, "%s does not play: %s", s->name, why); put_error(b, t); return; }
    puts_(b, uuid(s->id) ? "{\"station\":" : "{\"sound\":"); put_json(b, s->name);
    if (s->cc[0]) putf(b, ",\"country\":\"%s\"", s->cc);
    if (duck_sleep_left()) putf(b, ",\"stops_in_minutes\":%d", (duck_sleep_left() + 59) / 60);
    puts_(b, r ? ",\"playing\":true}" : ",\"playing\":\"it still connects\"}"); c->as_asked = r > 0 && asked;
}
static int star(const struct tune *s, char *err, size_t cap)
{
    pthread_mutex_lock(&F.lock);
    int i = 0; while (i < F.nfav && strcmp(F.fav[i].id, s->id)) i++;
    int full = i == FAVS_MAX;
    if (i == F.nfav && !full) { F.fav[F.nfav++] = *s; F.fav[i].own[0] = 0; }
    pthread_mutex_unlock(&F.lock);
    if (full) snprintf(err, cap, "there are %d favorites already: remove one first", FAVS_MAX); else save();
    return full ? -1 : 0;
}
static int unstar(const char *id)
{
    int gone = 0;
    pthread_mutex_lock(&F.lock);
    for (int i = 0; i < F.nfav; i++) if (!strcmp(F.fav[i].id, id)) { memmove(F.fav + i, F.fav + i + 1, sizeof *F.fav * (size_t)(--F.nfav - i)); gone = 1; }
    pthread_mutex_unlock(&F.lock);
    if (gone) save();
    return gone ? 0 : -1;
}

/* WORDS, all that was said of S, are its name, or its owner's name for it: who asked knows what plays */
static int very_one(const char *words, const struct tune *s)
{
    struct want w; char n[160]; want_of(&w, words, "");
    for (int own = 0; own < 2; own++) { fold(own ? s->own : s->name, n, sizeof n); squeeze(n); if (n[0] && !strcmp(n, w.s.tight)) return 1; }
    return 0;
}
/* A station that is known: by a favourite's name, or for no words the last one.  1: S, 0: none is meant, -1: a favourite, and there is none.  ANY: the words say no more than a name */
static int known(const char *words, int any, struct tune *s)
{
    char q[100]; fold(words, q, sizeof q); int fav = !q[0] || strstr(q, "favourite") || strstr(q, "favorite"), at = -1;
    pthread_mutex_lock(&F.lock);
    if (!q[0] && F.last.id[0]) *s = F.last, at = 0;             /* "play the radio": the last one, else a favourite */
    else if (F.nfav && (fav || any)) {
        at = fav_named(words); if (at < 0 && fav) at = 0;
        if (at >= 0) *s = F.fav[at];
    }
    pthread_mutex_unlock(&F.lock);
    return at >= 0 ? 1 : fav ? -1 : 0;
}
static const char no_favourite[] = "there is no favourite station yet: ask which station or kind of music to play", no_directory[] = "the directory of radio stations cannot be reached",
    no_station[] = "no station was found that this speaker can play; try the station's name alone, or a kind of music";

static void act_on(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; const struct limit *const l = c->l; struct buf *const b = c->b; char act[16], words[100], kind[12], cc[4], in[24], why[160] = ""; struct tune s, *all; struct player_now now; int n;
    memset(&s, 0, sizeof s);
    json_str(j, json_get(j, a, "action"), act, sizeof act); json_str(j, json_get(j, a, "search"), words, sizeof words); one_line(words);
    json_str(j, json_get(j, a, "kind"), kind, sizeof kind); json_str(j, json_get(j, a, "country"), cc, sizeof cc); json_str(j, json_get(j, a, "language"), in, sizeof in);
    for (char *c = cc; *c; c++) *c = (char)toupper((unsigned char)*c);
    if (strlen(cc) != 2 || !isupper((unsigned char)cc[0]) || !isupper((unsigned char)cc[1])) cc[0] = 0;
    if (!player_ready()) { put_error(b, "there is no radio on this speaker"); return; }
    player_now(&now); int pod = podcast_on(&now); const int timer = duck_sleep_left() && json_int(j, json_get(j, a, "minutes"), 0) <= 0;      /* a sleep timer of before: that is news too */
    if (!strcmp(act, "resume") || !strcmp(act, "seek") || (!strcmp(act, "play") && (!strcmp(kind, "podcast") || !strcmp(kind, "book"))) || (pod && (!strcmp(act, "next") || !strcmp(act, "previous"))))
        podcast_do(!strcmp(act, "play") && !words[0] ? "resume" : act, kind, words, in, (int)json_int(j, json_get(j, a, "seconds"), -30), l, b);
    else if (!strcmp(act, "stop")) {
        if (player_stop()) { puts_(b, "{\"stopped\":true}"); c->as_asked = 1; } else put_error(b, "no radio plays; other music has its own tool");
    } else if (!strcmp(act, "next") || !strcmp(act, "previous")) {
        if (!now.on) { put_error(b, "no radio plays"); return; }
        if (!player_skip(*act == 'n' ? 1 : -1)) { put_error(b, "the last search found only this station: search for something else"); return; }
        n = player_settled(9000, l, &s, why, sizeof why); told(c, n, &s, why, 0);
    } else if (!strcmp(act, "keep")) {              /* "save this station" */
        s = now.tune;
        if (!now.on) put_error(b, "no radio plays"); else if (pod) put_error(b, "podcasts need no keeping: they are found again, and where the user stopped is known"); else if (!station_on(&now)) put_error(b, "only stations are kept: this sound is always there"); else if (star(&s, why, sizeof why)) put_error(b, why);
        else { puts_(b, "{\"favourite\":"); put_json(b, s.name); puts_(b, "}"); }
    } else if (!strcmp(act, "play") && !strcmp(kind, "sound")) {
        if ((n = noise_named(words)) < 0) { put_error(b, "the sounds are white noise, pink noise, brown noise, rain and sea; nothing was started"); return; }
        noise_start(n); n = player_settled(3000, l, &s, why, sizeof why); told(c, n, &s, why, !timer);
    } else if (!strcmp(act, "play")) {
        n = known(words, !cc[0] && strcmp(kind, "genre"), &s);
        if (n > 0) { player_start(&source, &s, 1, 0); n = settled_one(&source, &s, l, why, sizeof why); told(c, n, &s, why, !timer && very_one(words, &s)); return; }
        if (n < 0) { put_error(b, no_favourite); return; }
        if (!(all = calloc(LIST_MAX, sizeof *all))) { put_error(b, "out of memory"); return; }
        n = find(words, kind, cc, all, LIST_MAX, l);
        if (limit_stopped(l)) put_error(b, "it was stopped");
        else if (n < 0) put_error(b, no_directory);
        else if (!n) put_error(b, no_station);
        else { player_start(&source, all, n, 0); n = player_settled(12000, l, &s, why, sizeof why); told(c, n, &s, why, !timer && very_one(words, &s)); }
        free(all);
    } else put_error(b, "action is play, stop, next, previous, resume, seek or keep");
}

void radio_tool(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; const long long minutes = json_int(j, json_get(j, a, "minutes"), 0); const int was = duck_sleep_left(), set = minutes > 0 && minutes <= 1440; const size_t from = b->n;
    if (set) duck_sleep((int)minutes * 60);         /* "for an hour" */
    act_on(c);
    if (set && !b->bad && !strncmp(b->p + from, "{\"error\"", 8)) duck_sleep(was);        /* nothing of it was started: what plays has the timer it had */
}

int radio_now(struct buf *b)
{
    struct player_now now; const struct tune *t = &now.tune; player_now(&now);
    if (!now.on) return 0;
    if (podcast_on(&now)) { puts_(b, "\"show\":"); put_json(b, t->by); puts_(b, ",\"episode\":"); put_json(b, t->name); }
    else { puts_(b, station_on(&now) ? "\"song\":\"not known\",\"station\":" : "\"sound\":"); put_json(b, t->name); }
    return 1;
}

int radio_tell(struct buf *b)
{
    struct player_now now; player_now(&now);
    if (now.on && !now.of->wakes) puts_(b, podcast_on(&now) ? ", a podcast or audiobook plays" : station_on(&now) ? ", the radio plays" : ", a sound to sleep by plays");
    return now.on;
}

/* ---------------------------------------------------------------- an alarm's */

const char *radio_find(const char *words, const struct limit *l, struct tune *s)
{
    int n = known(words, 1, s);
    if (!n) n = find(words, "", "", s, 1, l) + 1;       /* 0: no directory, 1: none, 2: S */
    else return n > 0 ? NULL : no_favourite;
    return n == 2 ? NULL : n ? no_station : no_directory;
}
void radio_put(struct buf *b, const struct tune *s) { put_station(b, s, 1); }
int radio_get(const struct json *j, int t, struct tune *s) { return get_station(j, t, s); }

/* ---------------------------------------------------------------- the page */

void radio_page(struct buf *b)
{
    static const char *const states[] = { "off", "tuning", "playing", "reconnecting", "paused", "failed" };
    struct player_now now; int ready = player_ready(); player_now(&now);
    putf(b, "{\"running\":%s,\"state\":\"%s\",\"aac\":%s,\"station\":", ready ? "true" : "false", states[now.state], ready && aac_stream_usable() ? "true" : "false");
    int pod = podcast_on(&now); const struct tune *t = &now.tune;
    if (station_on(&now) && now.state != PLAYER_OFF) put_station(b, t, 0); else puts_(b, "null");
    puts_(b, ",\"sound\":"); if (now.has && now.of == &noise_source && now.state != PLAYER_OFF) put_json(b, t->id); else puts_(b, "null");
    putf(b, ",\"stops_in\":%d,\"sounds\":[", now.on ? duck_sleep_left() : 0);
    for (int i = 0; i < NOISES; i++) putf(b, "%s{\"id\":\"%s\",\"name\":\"%s\"}", i ? "," : "", noise_id(i), noise_name(i));
    puts_(b, "]");
    puts_(b, ",\"podcast\":");
    if (pod && now.state != PLAYER_OFF) { puts_(b, "{\"show\":"); put_json(b, t->by); puts_(b, ",\"episode\":"); put_json(b, t->name); putf(b, ",\"at\":%lld,\"length\":%d}", t->at.ms / 1000, t->secs); } else puts_(b, "null");
    puts_(b, ",\"why\":"); put_json(b, now.why);
    pthread_mutex_lock(&F.lock);
    puts_(b, ",\"favourites\":[");
    for (int i = 0; i < F.nfav; i++) { if (i) puts_(b, ","); put_station(b, &F.fav[i], 0); }
    putf(b, "],\"search\":{\"seq\":%d,\"busy\":%s,\"words\":", F.page.seq, F.page.busy ? "true" : "false"); put_json(b, F.page.words);
    puts_(b, ",\"why\":"); put_json(b, F.page.why); puts_(b, ",\"stations\":[");
    for (int i = 0; i < F.page.n; i++) { if (i) puts_(b, ","); put_station(b, &F.page.s[i], 0); }
    puts_(b, "]}}");
    pthread_mutex_unlock(&F.lock);
}

struct job { char words[80]; struct tune s; const struct tune_source *of; };
static void *search_thread(void *arg)
{
    struct job *k = arg; struct tune *l = calloc(LIST_MAX, sizeof *l);
    int n = l ? find(k->words, "", "", l, LIST_MAX, NULL) : -1;
    pthread_mutex_lock(&F.lock);
    F.page.n = n > 0 ? n : 0; if (n > 0) memcpy(F.page.s, l, sizeof *l * (size_t)n);
    snprintf(F.page.why, sizeof F.page.why, "%s", n < 0 ? "The directory of radio stations cannot be reached now." : n ? "" : "No station found that this Echo can play.");
    F.page.busy = 0; F.page.seq++;
    pthread_mutex_unlock(&F.lock);
    free(l); free(k);
    return NULL;
}
static void *play_thread(void *arg) { struct job *k = arg; char why[160]; settled_one(k->of, &k->s, NULL, why, sizeof why); free(k); return NULL; }
static int play_job(struct job *k)          /* K->s from K->of, for nobody who waits; K is gone after it.  -1: no memory */
{
    pthread_t t; player_start(k->of, &k->s, 1, 0);
    if (!pthread_create(&t, NULL, play_thread, k)) { pthread_detach(t); return 0; }
    free(k); return -1;
}
void radio_wake(const struct tune *s)
{
    struct job *k = player_ready() ? calloc(1, sizeof *k) : NULL;
    if (k) { k->s = *s; k->of = &waking; play_job(k); }
}

int radio_page_do(const char *what, char *err, size_t cap)
{
    const char *sp = strchr(what, ' '), *arg = sp ? sp + 1 : ""; size_t l = sp ? (size_t)(sp - what) : strlen(what); char id[40]; struct tune s; int found = 0, fav = -1;
#define IS(w) (l == sizeof w - 1 && !memcmp(what, w, l))
    if (!player_ready()) { snprintf(err, cap, "the radio works when the Echo answers directly"); return -1; }
    if (IS("stop")) { player_stop(); return 0; }
    if (IS("sound")) { for (int i = 0; i < NOISES; i++) if (!strcmp(noise_id(i), arg)) { noise_start(i); return 0; } snprintf(err, cap, "bad request"); return -1; }
    if (IS("go") || IS("seek")) { if (*what == 'g' ? player_go() : player_seek(atoi(arg))) return 0; snprintf(err, cap, *what == 'g' ? "there is nothing to go on with" : "the episode is not that long"); return -1; }
    struct job *k = calloc(1, sizeof *k); pthread_t t;
    if (!k) { snprintf(err, cap, "out of memory"); return -1; }
    if (IS("search")) {
        snprintf(k->words, sizeof k->words, "%s", arg); one_line(k->words);
        pthread_mutex_lock(&F.lock);
        int busy = F.page.busy; if (!busy && k->words[0]) { F.page.busy = 1; F.page.n = 0; F.page.why[0] = 0; snprintf(F.page.words, sizeof F.page.words, "%s", k->words); }
        pthread_mutex_unlock(&F.lock);
        if (busy || !k->words[0]) { snprintf(err, cap, busy ? "the last search still runs" : "type a station, a kind of music or a town"); free(k); return -1; }
        if (pthread_create(&t, NULL, search_thread, k)) { pthread_mutex_lock(&F.lock); F.page.busy = 0; pthread_mutex_unlock(&F.lock); free(k); snprintf(err, cap, "out of memory"); return -1; }
        pthread_detach(t);
        return 0;
    }
    struct player_now now; player_now(&now);
    snprintf(id, sizeof id, "%.*s", (int)strcspn(arg, " "), arg);
    pthread_mutex_lock(&F.lock);            /* only stations the Echo found itself: the page names them by id, never by address */
    for (int i = 0; i < F.nfav && !found; i++) if (!strcmp(F.fav[i].id, id)) { s = F.fav[i]; found = 1; fav = i; }
    for (int i = 0; i < F.page.n && !found; i++) if (!strcmp(F.page.s[i].id, id)) { s = F.page.s[i]; found = 1; }
    if (!found && station_on(&now) && !strcmp(now.tune.id, id)) { s = now.tune; found = 1; }
    if (IS("name") && fav >= 0) { const char *n = strchr(arg, ' '); snprintf(F.fav[fav].own, sizeof F.fav[fav].own, "%s", n ? n + 1 : ""); one_line(F.fav[fav].own); }
    pthread_mutex_unlock(&F.lock);
    int rc = 0;                             /* (S is read where FOUND only) */
    if (!found) { snprintf(err, cap, "that station is not known any more: search again"); rc = -1; }
    else if (IS("play")) { k->s = s; k->of = &source; if (!play_job(k)) return 0; snprintf(err, cap, "out of memory"); return -1; }
    else if (IS("star")) rc = star(&s, err, cap);
    else if (IS("unstar")) unstar(id);
    else if (IS("name") && fav >= 0) save();
    else { snprintf(err, cap, "bad request"); rc = -1; }
#undef IS
    free(k);
    return rc;
}

void radio_begin(void) { if (!player_ready()) { load(); podcast_begin(); player_begin(); } }
