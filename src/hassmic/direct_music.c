/* Music by name in direct mode: "play Kind of Blue", "play some jazz in the kitchen", "play it here too", "what is this?".
 *
 * Music Assistant finds, plays and groups; mass.c speaks to it, Sendspin brings the sound.  Here is what lies between it and an
 * AI: which of its answers is the one that was asked for, which rooms are meant, and whether it came to pass.  A room is one of
 * Music Assistant's players, by its name there.  Nothing is said to play that Music Assistant did not take, and a player that it
 * left out of a group (it does so without a word) is looked for afterwards. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "direct_match.h"
#include "direct_music.h"
#include "direct_player.h"
#include "direct_radio.h"
#include "duck.h"
#include "mass.h"

#define ROOMS_MAX 128
#define NAMES_MAX 30                        /* told to an AI: they are paid for with every question */
#define FOUND_MAX 6                         /* looked at of each kind */
#define ASK_MS 8000
#define SEARCH_MS 15000                     /* a streaming service may take its time */
#define PLAYS_MS 8000                       /* from "play this" to the first sound */

/* ---------------------------------------------------------------- the rooms */

struct rooms { int n; struct mass_room r[ROOMS_MAX]; };
static void look(struct rooms *o) { o->n = mass_rooms(o->r, ROOMS_MAX); }

int music_rooms(struct buf *b)
{
    struct rooms *o = malloc(sizeof *o); int n = 0;
    if (!o) return 0;
    look(o);
    for (int i = 0, k; i < o->n && n < NAMES_MAX; i++) {
        for (k = 0; k < i && strcmp(o->r[k].name, o->r[i].name); ) k++;
        if (k < i || !o->r[i].name[0]) continue;
        if (n++) puts_(b, ",");
        put_json(b, o->r[i].name);
    }
    free(o);
    return n;
}
static int here(const struct rooms *o) { int i = 0; while (i < o->n && !o->r[i].here) i++; return i < o->n ? i : -1; }
static int named(const struct rooms *o, const char *name)       /* as it is written, else as it is said; -1 none */
{
    char a[100], b[100]; fold(name, a, sizeof a);
    for (int i = 0; i < o->n; i++) if (!strcmp(o->r[i].name, name)) return i;
    for (int i = 0; i < o->n; i++) { fold(o->r[i].name, b, sizeof b); if (a[0] && !strcmp(a, b)) return i; }
    return -1;
}
/* whose music I plays: its leader's, or its group's */
static const char *lead(const struct rooms *o, int i) { return o->r[i].leader[0] ? o->r[i].leader : o->r[i].id; }
static int state(const struct rooms *o, int i)
{
    int s = o->r[i].state;
    for (int k = 0; k < o->n; k++) if (!strcmp(o->r[k].id, lead(o, i)) && o->r[k].state) s = o->r[k].state;
    return s;
}
static int with(const struct rooms *o, int i) { int n = 0; for (int k = 0; k < o->n; k++) n += !strcmp(lead(o, k), lead(o, i)); return n; }
static void put_rooms(struct buf *b, const struct rooms *o, int i)      /* all that play what I does */
{
    int n = 0; puts_(b, "\"rooms\":[");
    for (int k = 0; k < o->n; k++) if (!strcmp(lead(o, k), lead(o, i))) { if (n++) puts_(b, ","); put_json(b, o->r[k].name); }
    puts_(b, "]");
}
/* the room whose music is meant when none was named: this one's while it plays, else the only one that does.  -1, and B says why */
static int source(const struct rooms *o, int not, struct buf *b)
{
    int at = -1, more = 0, h = here(o);
    if (h >= 0 && h != not && state(o, h) == 1) return h;
    for (int i = 0; i < o->n; i++) {
        if (state(o, i) != 1 || i == not) continue;
        if (at >= 0 && strcmp(lead(o, at), lead(o, i))) more = 1; else if (at < 0) at = i;
    }
    if (more) put_error(b, "different music plays in several rooms: ask which one is meant, and give it as from");
    else if (at < 0) put_error(b, not >= 0 && state(o, not) == 1 ? "it plays there already" : "no music from Music Assistant plays in another room; the radio and podcasts stay at their own speaker");
    return more ? -1 : at;
}

/* ---------------------------------------------------------------- what is asked of Music Assistant */

/* WHAT with ARGS, which is freed.  0, or -1 and B says why */
static int command(const char *what, struct buf *args, const struct limit *l, struct buf *b)
{
    char why[200] = "out of memory", t[260]; int rc = args->bad ? -1 : mass_ask(what, args->p, ASK_MS, l, NULL, why, sizeof why);
    buf_free(args);
    if (rc && b) { snprintf(t, sizeof t, "it was not done: %s", why); put_error(b, t); }
    return rc;
}
static struct buf arg(const char *name, const char *value) { struct buf a = { 0 }; puts_(&a, "{\""); puts_(&a, name); puts_(&a, "\":"); put_json(&a, value); return a; }
/* the queue that PLAYER plays from now: its own, or its group's */
static void queue_of(const char *player, char *out, size_t cap, const struct limit *l)
{
    struct buf a = arg("player_id", player); char *t = NULL, why[80]; struct json j = { 0 };
    puts_(&a, "}"); out[0] = 0;
    if (!a.bad && !mass_ask("player_queues/get_active_queue", a.p, ASK_MS, l, &t, why, sizeof why) && t && !json_parse(&j, t, strlen(t))) json_str(&j, json_get(&j, 0, "queue_id"), out, cap);
    if (!out[0]) snprintf(out, cap, "%s", player);
    json_free(&j); free(t); buf_free(&a);
}
/* Waits until what plays at ID is as WANT says ("": it plays; else it belongs to WANT), and has a look: I is where ID is then.  0: not in time */
static int comes(struct rooms *o, const char *id, const char *want, int ms, const struct limit *l, int *i)
{
    long long until = limit_end(l, ms);
    for (;; usleep(50000)) {
        look(o); *i = 0; while (*i < o->n && strcmp(o->r[*i].id, id)) ++*i;
        if (*i == o->n) *i = -1;
        else if (*want ? !strcmp(lead(o, *i), want) : state(o, *i) == 1) return 1;
        if (limit_now() >= until || limit_stopped(l)) return 0;
    }
}

/* ---------------------------------------------------------------- finding it */

static const struct { const char *said, *type, *list; } kinds[] = { { "song", "track", "tracks" }, { "album", "album", "albums" }, { "artist", "artist", "artists" },
                                                                    { "playlist", "playlist", "playlists" }, { "genre", "genre", "genres" } };
#define KINDS (int)(sizeof kinds / sizeof *kinds)
struct item { char uri[600], name[200], by[200]; int kind, score, exact; };

/* how much of what was SAID is in it, in percent; ARTIST: what was said of who made it */
static int score(struct item *t, const struct said *w, const struct said *artist)
{
    char n[260], tight[260], by[260]; int k = 0, a = 0;
    fold(t->name, n, sizeof n); snprintf(tight, sizeof tight, "%s", n); squeeze(tight); t->exact = !strcmp(tight, w->tight);
    for (int i = 0; i < w->n; i++) k += has_word(n, tight, w->word[i]);
    k = t->exact ? 120 : w->n ? k * 100 / w->n : 50;
    fold(t->by, by, sizeof by); snprintf(tight, sizeof tight, "%s", by); squeeze(tight);
    for (int i = 0; i < artist->n; i++) a += has_word(by, tight, artist->word[i]);
    if (artist->n && t->by[0] && a < artist->n) { t->exact = 0; k = k * (artist->n + a) / (2 * artist->n); }       /* (somebody else's: half as good) */
    return k;
}
/* what Music Assistant has of the kinds in TYPES (bits) that fits, the best first: how many, -1 and WHY */
static int find(const char *name, const char *artist, unsigned types, struct item *out, const struct limit *l, char *why, size_t cap)
{
    static const char *const fillers[] = { "the", "a", "my", "some", "music", "songs", "song", "album", "playlist", NULL };
    struct buf a = { 0 }; struct said w, by; struct json j = { 0 }; char *t = NULL, q[300]; int n = 0, k = 0;
    said_of(&w, name, fillers); said_of(&by, artist, fillers);
    snprintf(q, sizeof q, "%s%s%s", artist, artist[0] ? " - " : "", name);       /* (as it splits them itself) */
    a = arg("search_query", q); puts_(&a, ",\"limit\":6,\"media_types\":[");
    for (int i = 0; i < KINDS; i++) if (types & 1u << i) { if (k++) puts_(&a, ","); put_json(&a, kinds[i].type); }
    puts_(&a, "]}");
    if (a.bad || mass_ask("music/search", a.p, SEARCH_MS, l, &t, why, cap)) n = -1;
    else if (t && !json_parse(&j, t, strlen(t))) for (int i = 0; i < KINDS; i++) {
        int of = 0;
        if (types & 1u << i) JSON_EACH(&j, json_get(&j, 0, kinds[i].list), x) {
            struct item m; size_t o = 0; int u = json_get(&j, x, "uri"), at = n; memset(&m, 0, sizeof m); m.kind = i;
            if (++of > FOUND_MAX || !json_str(&j, u, m.uri, sizeof m.uri) || strlen(m.uri) == sizeof m.uri - 1 || json_type(&j, json_get(&j, x, "available")) == J_FALSE) continue;
            json_str(&j, json_get(&j, x, "name"), m.name, sizeof m.name);
            JSON_EACH(&j, json_get(&j, x, "artists"), y) { char p[100]; if (o < sizeof m.by && json_str(&j, json_get(&j, y, "name"), p, sizeof p)) o += (size_t)snprintf(m.by + o, sizeof m.by - o, "%s%s", o ? ", " : "", p); }
            if ((m.score = score(&m, &w, &by)) < 50) continue;
            while (at && out[at - 1].score < m.score) { out[at] = out[at - 1]; at--; }       /* (of equals the one that it gave first) */
            out[at] = m; n++;
        }
    }
    json_free(&j); free(t); buf_free(&a);
    return n;
}

/* ---------------------------------------------------------------- the AIs' tool */

static void started(struct tool_call *c, struct rooms *o, const char *id, int asked)       /* "rooms" and whether it is heard; ASKED: it is what was asked for */
{
    struct buf *const b = c->b; int i, on = comes(o, id, "", PLAYS_MS, c->l, &i);
    if (i >= 0) { puts_(b, ","); put_rooms(b, o, i); }
    if (!on) puts_(b, ",\"note\":\"Music Assistant took it, but no sound came yet: say so\"");
    puts_(b, "}"); c->as_asked = on && asked;
}
static void play(struct tool_call *c, struct rooms *o, int at, const char *name, const char *artist, const char *kind)
{
    const struct limit *const l = c->l; struct buf *const b = c->b; char queue[96], id[96], why[200] = ""; struct item *t; unsigned types = 0; int any = 0;
    snprintf(id, sizeof id, "%s", o->r[at].id); queue_of(id, queue, sizeof queue, l);
    if (!name[0]) {                         /* "go on": what it played last */
        struct buf a = arg("queue_id", queue); puts_(&a, "}");
        if (command("player_queues/resume", &a, l, b)) return;
        int i, on = comes(o, id, "", PLAYS_MS, l, &i);
        puts_(b, on ? "{\"goes_on\":" : "{\"goes_on\":false,\"last\":"); put_json(b, i >= 0 ? o->r[i].playing : ""); if (i >= 0) { puts_(b, ","); put_rooms(b, o, i); } puts_(b, "}");
        return;
    }
    if (!(t = malloc(sizeof *t * FOUND_MAX * (size_t)KINDS))) { put_error(b, "out of memory"); return; }
    for (int i = 0; i < KINDS; i++) if (!strcmp(kinds[i].said, kind)) types = 1u << i;
    /* what was asked for first; then whatever else is called so: a kind of music is often only somebody's playlist, or has nothing in it */
    for (int pass = types ? 0 : 1; pass < 2; pass++) {
        int n = find(name, artist, pass ? ((1u << KINDS) - 1) & ~types : types, t, l, why, sizeof why);
        if (n < 0) { char s[260]; snprintf(s, sizeof s, "Music Assistant could not search: %s", why); put_error(b, s); goto out; }
        any += n;
        for (int i = 0; i < n && i < 2; i++) {
            struct buf a = arg("queue_id", queue); put_pair(&a, "media", t[i].uri); puts_(&a, ",\"option\":\"replace\"}");
            int rc = a.bad ? -1 : mass_ask("player_queues/play_media", a.p, SEARCH_MS, l, NULL, why, sizeof why); buf_free(&a);
            if (limit_stopped(l)) { put_error(b, "it was stopped"); goto out; }
            if (rc) continue;
            puts_(b, "{\"playing\":"); put_json(b, t[i].name); if (t[i].by[0]) { puts_(b, ",\"by\":"); put_json(b, t[i].by); }
            puts_(b, ",\"kind\":"); put_json(b, kinds[t[i].kind].said);
            const int exact = t[i].exact && !(pass && types); if (!exact) puts_(b, ",\"exactly_that\":false");
            started(c, o, id, exact);
            goto out;
        }
    }
    if (any) { char s[260]; snprintf(s, sizeof s, "Music Assistant found it, but cannot play it: %s", why); put_error(b, s); }
    else put_error(b, "Music Assistant has nothing of that name; nothing was changed. Another spelling may help, or the radio for a kind of music");
out:
    free(t);
}
static void what_plays(const struct rooms *o, struct buf *b)
{
    struct player_now *own = malloc(sizeof *own); int n = 0, h = here(o);
    puts_(b, "{\"here\":");
    if (own) player_now(own);
    if (own && own->on) { put_json(b, own->tune.name); if (own->tune.by[0]) { puts_(b, ",\"of\":"); put_json(b, own->tune.by); } }     /* (the radio or a podcast) */
    else put_json(b, h >= 0 && state(o, h) == 1 ? o->r[h].playing : "nothing");
    puts_(b, ",\"playing\":[");
    for (int i = 0, k; i < o->n; i++) {
        for (k = 0; k < i && strcmp(lead(o, k), lead(o, i)); ) k++;
        if (k < i || !state(o, i)) continue;
        const char *what = o->r[i].playing; for (k = 0; k < o->n; k++) if (!strcmp(o->r[k].id, lead(o, i)) && o->r[k].playing[0]) what = o->r[k].playing;
        puts_(b, n++ ? ",{\"what\":" : "{\"what\":"); put_json(b, what); puts_(b, state(o, i) == 2 ? ",\"paused\":true," : ","); put_rooms(b, o, i); puts_(b, "}");
    }
    puts_(b, "]}");
    free(own);
}

void music_now(int sounds, struct buf *b)
{
    puts_(b, "{");
    if (!radio_now(b)) {
        struct rooms *o = mass_up() ? malloc(sizeof *o) : NULL; int h = -1;
        if (o) { look(o); h = here(o); }
        puts_(b, "\"playing\":"); put_json(b, h >= 0 && state(o, h) == 1 ? o->r[h].playing : sounds ? "music from another device, which does not say its name" : "nothing");
        free(o);
    }
    if (duck_sleep_left()) putf(b, ",\"stops_in_minutes\":%d", (duck_sleep_left() + 59) / 60);
    puts_(b, "}");
}

void music_tool(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; const struct limit *const l = c->l; struct buf *const b = c->b; char act[16], name[150], artist[100], kind[12], room[96], from[96], id[96], to[96]; int at, of, i;
    json_str(j, json_get(j, a, "do"), act, sizeof act); json_str(j, json_get(j, a, "search"), name, sizeof name); json_str(j, json_get(j, a, "artist"), artist, sizeof artist);
    json_str(j, json_get(j, a, "kind"), kind, sizeof kind); json_str(j, json_get(j, a, "room"), room, sizeof room); json_str(j, json_get(j, a, "from"), from, sizeof from);
    if (!mass_up()) { put_error(b, "Music Assistant is not connected at the moment"); return; }
    struct rooms *o = malloc(sizeof *o); if (!o) { put_error(b, "out of memory"); return; }
    look(o); at = room[0] ? named(o, room) : here(o);
    if (!strcmp(act, "now")) { what_plays(o, b); goto out; }
    if (at < 0) { put_error(b, room[0] ? "Music Assistant has no speaker of that name" : "Music Assistant does not know this speaker yet: it has to be paired with it (settings page, Music & Bluetooth)"); goto out; }
    if (!o->r[at].avail) { put_error(b, "that speaker cannot be reached"); goto out; }
    snprintf(id, sizeof id, "%s", o->r[at].id);
    if (!strcmp(act, "play")) play(c, o, at, name, artist, kind);
    else if (!strcmp(act, "add_room") || !strcmp(act, "move")) {
        if (from[0]) { if ((of = named(o, from)) < 0) put_error(b, "Music Assistant has no speaker of that name"); } else of = source(o, at, b);
        if (of < 0) goto out;
        const int together = !strcmp(lead(o, of), lead(o, at)); struct buf q;
        snprintf(to, sizeof to, "%s", lead(o, of));
        if (*act == 'a') {
            if (!together) {
                q = arg("target_player", to); puts_(&q, ",\"player_ids_to_add\":["); put_json(&q, id); puts_(&q, "]}");
                if (command("players/cmd/set_members", &q, l, b)) goto out;
                if (!comes(o, id, to, 5000, l, &i)) { put_error(b, "Music Assistant did not let these two speakers play together"); goto out; }
            }
            puts_(b, "{\"done\":true");
        } else if (together && !strcmp(to, id)) {       /* it is there already, and stays there alone */
            int n = 0; q = arg("target_player", id); puts_(&q, ",\"player_ids_to_remove\":[");
            for (int k = 0; k < o->n; k++) if (k != at && !strcmp(lead(o, k), id)) { if (n++) puts_(&q, ","); put_json(&q, o->r[k].id); }
            puts_(&q, "]}");
            if (command("players/cmd/set_members", &q, l, b)) goto out;
            for (long long until = limit_end(l, 5000); comes(o, id, id, 0, l, &i) && with(o, i) > 1 && limit_now() < until; ) usleep(50000);
            puts_(b, "{\"done\":true");
        } else {
            char src[96]; queue_of(to, src, sizeof src, l);
            q = arg("source_queue_id", src); put_pair(&q, "target_queue_id", id); puts_(&q, ",\"auto_play\":true}");
            if (command("player_queues/transfer", &q, l, b)) goto out;
            puts_(b, "{\"done\":true");
        }
        started(c, o, id, 1);
    } else if (!strcmp(act, "stop") || !strcmp(act, "next") || !strcmp(act, "previous")) {
        const int stop = *act == 's'; struct buf q;
        if (o->r[at].here) {                /* whatever plays here, from wherever */
            if (music_do(stop ? "pause" : act)) { puts_(b, "{\"done\":true}"); c->as_asked = 1; } else put_error(b, "nothing plays here");
            goto out;
        }
        if (!state(o, at)) { put_error(b, "nothing plays there"); goto out; }
        if (stop && with(o, at) > 1) { q = arg("player_id", id); puts_(&q, "}"); if (command("players/cmd/ungroup", &q, l, b)) goto out; }        /* (the other rooms play on) */
        else {
            queue_of(id, to, sizeof to, l); q = arg("queue_id", to); puts_(&q, "}");
            if (command(stop ? "player_queues/pause" : *act == 'n' ? "player_queues/next" : "player_queues/previous", &q, l, b)) goto out;
        }
        puts_(b, "{\"done\":true}"); c->as_asked = 1;
    } else put_error(b, "do is play, add_room, move, stop, next, previous or now");
out:
    free(o);
}
