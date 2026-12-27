#include "direct_health.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_limit.h"
#include "direct_models.h"
#include "direct_own.h"
#include "direct_usage.h"
#include "statefile.h"
#include "../third_party/monocypher.h"

#define FAILED_S 60                         /* one that was there and failed all the same comes second for so long */

/* the last one, until something works again */
pthread_mutex_t note_lock = PTHREAD_MUTEX_INITIALIZER;
struct trouble_note health_note;
void health_noted(enum trouble what, const char *who)
{
    if (what == T_CUT) return;
    pthread_mutex_lock(&note_lock);
    health_note.what = what; health_note.at = mono(); snprintf(health_note.who, sizeof health_note.who, "%s", who); snprintf(health_note.said, sizeof health_note.said, "%s", fault_said);
    pthread_mutex_unlock(&note_lock);
}

/* ---------------------------------------------------------------- how each service did last */

struct tried tried[USES]; static int ntried;     /* the oldest first; tried_lock, a leaf */
pthread_mutex_t tried_lock = PTHREAD_MUTEX_INITIALIZER;
void use_id_of(struct use u, use_id id)
{
    static const char *const f[] = { "service", "voice", "api", "effort", "language" }; struct buf b = { 0 }; char v[KEY_MAX], usual[100]; int part = part_of(u.as), from = entry_of(part, u.o);
    puts_(&b, u.as);
    put_json(&b, conf_str(from, "model", usual_of(part, u.o, "model", usual, sizeof usual), v, sizeof v));
    put_json(&b, service_url(&conf, u.o, v, sizeof v)); put_json(&b, service_key(u.o, v, sizeof v));
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) put_json(&b, conf_str(from, f[i], "", v, sizeof v));
    if (part == SAY) puts_(&b, speech_of(u.o)->way->id);
    crypto_blake2b(id, sizeof(use_id), (const uint8_t *)b.p, b.p ? b.n : 0);
    crypto_wipe(v, sizeof v); if (b.p) crypto_wipe(b.p, b.n);
    buf_free(&b);
}
int id_in(use_id *list, int n, const use_id id) { for (int i = 0; i < n; i++) if (!memcmp(list[i], id, sizeof(use_id))) return i; return -1; }
int tried_at(const use_id id)        /* its place in TRIED, -1; tried_lock held */
{
    static int loaded; char p[300], line[300], hex[33], what[16]; struct names a; FILE *f;
    if (!loaded) {
        loaded = 1; state_path(p, sizeof p, "direct-tried");
        if ((f = fopen(p, "r"))) {
            while (ntried < USES && fgets(line, sizeof line, f)) {
                int t = 0, n = sscanf(line, "%32s %15s %99s %63s", hex, what, a.model, a.voice), ok = n >= 2 && strlen(hex) == 32; unsigned v;
                for (int i = 0; ok && i < 16; i++) if ((ok = sscanf(hex + 2 * i, "%2x", &v) == 1)) tried[ntried].id[i] = (uint8_t)v;
                while (t < T_KINDS && strcmp(troubles[t].id, what)) t++;
                if (!ok || t == T_KINDS) continue;
                if (n == 4 && strcmp(a.model, "-")) snprintf(tried[ntried].instead.model, sizeof a.model, "%s", a.model);
                if (n == 4 && strcmp(a.voice, "-")) snprintf(tried[ntried].instead.voice, sizeof a.voice, "%s", a.voice);
                tried[ntried++].what = (enum trouble)t;
            }
            fclose(f);
        }
    }
    for (int i = 0; i < ntried; i++) if (!memcmp(tried[i].id, id, sizeof(use_id))) return i;
    return -1;
}
__thread struct names names_took;          /* what this thread's last request was done with, where that was not what the settings say */
/* U's request ended with T, after MS (0: a question, whose time says little).  `fault_said` has the service's words */
void did_go(struct use u, enum trouble t, long ms)
{
    use_id id; char p[300], hex[33];
    if (t == T_CUT || t == T_HERE) return;
    use_id_of(u, id);
    pthread_mutex_lock(&tried_lock);
    int i = tried_at(id), new = i < 0 || tried[i].what != t;
    if (i < 0) {
        if (ntried == USES) memmove(tried, tried + 1, sizeof *tried * (size_t)--ntried);
        i = ntried++; memset(&tried[i], 0, sizeof *tried); memcpy(tried[i].id, id, sizeof id);
    }
    if (!t) { new |= memcmp(&tried[i].instead, &names_took, sizeof names_took) != 0; tried[i].instead = names_took; }
    tried[i].what = t; tried[i].ms = ms; snprintf(tried[i].said, sizeof tried[i].said, "%s", t ? fault_said : "");
    if (new) {                              /* (not after every question: it is flash) */
        struct buf b = { 0 };
        for (i = 0; i < ntried; i++) {
            hex_of(hex, tried[i].id, 16);
            puts_(&b, hex); puts_(&b, " "); puts_(&b, troubles[tried[i].what].id);
            putf(&b, " %s %s\n", tried[i].instead.model[0] ? tried[i].instead.model : "-", tried[i].instead.voice[0] ? tried[i].instead.voice : "-");
        }
        state_path(p, sizeof p, "direct-tried");
        if (!b.bad) statefile_write(p, 0600, b.p, b.n);
        buf_free(&b);
    }
    pthread_mutex_unlock(&tried_lock);
}

/* An AI at a server that may leave what its model thinks in the text (ai_way's `mixes`): 1 when it is known not to, since a whole answer of it was seen.  Only then
 * may the beginning of one be taken for the answer.  IS: seen now, -1: nothing new */
int health_tidy(int route, int is)
{
    static use_id known[2 * ROUTES_MAX]; static int n, at; use_id id; use_id_of((struct use){ "ai", route }, id);      /* note_lock */
    pthread_mutex_lock(&note_lock);
    int i = id_in(known, n, id);
    if (is == 0 && i >= 0) memmove(known[i], known[--n], sizeof id);
    if (is > 0 && i < 0) { if (n < 2 * ROUTES_MAX) i = n++; else i = at++ % n; memcpy(known[i], id, sizeof id); }
    pthread_mutex_unlock(&note_lock);
    return is < 0 ? i >= 0 : is;
}

/* ---------------------------------------------------------------- which speech service */

/* Listening and speaking each have a service and may have a second one ("backup"), which stands in when the first
 * fails.  Which comes first is as saved, or the one at home or in the cloud when somebody asked for that (state/speech) */
static struct { char base[256]; time_t until; } down[4]; static int down_at;        /* note_lock.  The speech services that failed: until they answer again, and not before UNTIL */
int speech_wish(void)                /* 1 home, 0 cloud, -1 as saved */
{
    char p[300], w[12] = ""; FILE *f; state_path(p, sizeof p, "speech");
    if ((f = fopen(p, "r"))) { if (!fgets(w, sizeof w, f)) w[0] = 0; fclose(f); }
    return !strncmp(w, "home", 4) ? 1 : !strncmp(w, "cloud", 5) ? 0 : -1;
}
int speech_wish_keep(const char *where)
{
    char p[300], w[16]; state_path(p, sizeof p, "speech"); snprintf(w, sizeof w, "%s\n", where);
    return statefile_write(p, 0644, w, strlen(w)) ? -1 : 0;
}
int is_down(int o)
{
    char u[256]; int is = 0; service_url(&conf, o, u, sizeof u);
    pthread_mutex_lock(&note_lock);
    for (int i = 0; i < 4; i++) is |= !strcmp(down[i].base, u);
    pthread_mutex_unlock(&note_lock);
    return is;
}
int health_mark(const char *u, int well, int s)        /* down for S seconds at least.  1: it was otherwise until now */
{
    int i = 0;
    pthread_mutex_lock(&note_lock);
    while (i < 4 && strcmp(down[i].base, u)) i++;
    int was = i == 4;
    if (was && !well) { i = down_at++ % 4; snprintf(down[i].base, sizeof down[i].base, "%s", u); }
    if (well && !was) down[i].base[0] = 0;
    if (!well) down[i].until = mono() + s;
    pthread_mutex_unlock(&note_lock);
    return was != well;
}
void health_went(int part, int o, enum trouble t)      /* how O's service did */
{
    char u[256]; service_url(&conf, o, u, sizeof u);
    did_go((struct use){ part_names[part], o }, t, 0); if (t) usage_failed(part_names[part], troubles[t].id);
    health_mark(u, !t, patience(FAILED_S) / 1000);
}
/* PART's services as the user wants them: the first's token, the other's in *THEN (-1 none) */
int choice_of(int part, int *then)
{
    int a = json_get(&conf, 0, part_names[part]), b = json_get(&conf, a, "backup"), wish = speech_wish(), swap = b >= 0 && wish >= 0 && at_home(a) != wish && at_home(b) == wish;
    *then = swap ? a : b;
    return swap ? b : a;
}
int service_of(int part, int *then)  /* the same in the order to try them: one that failed comes second */
{
    int b, a = choice_of(part, &b), swap = b >= 0 && is_down(a) && !is_down(b);
    *then = swap ? a : b;
    return swap ? b : a;
}
int health_rests(const char *u)
{
    int is = 0;
    pthread_mutex_lock(&note_lock);
    for (int i = 0; i < 4; i++) is |= !strcmp(down[i].base, u) && mono() < down[i].until;
    pthread_mutex_unlock(&note_lock);
    return is;
}
static int speech_use(const char *where, char *out, size_t cap)
{
    if (where) {
        int want = !strcmp(where, "home"), ok = 1;
        for (int i = 0; i < 2; i++) { int a = json_get(&conf, 0, part_names[i]), b = json_get(&conf, a, "backup"); ok &= at_home(a) == want || (b >= 0 && at_home(b) == want); }
        if (!ok) { snprintf(out, cap, "no %s speech service is set up for both listening and speaking; it can be added on the AI page", where); return -1; }
        if (speech_wish_keep(where)) { snprintf(out, cap, "it could not be saved"); return -1; }
        pthread_mutex_lock(&note_lock); memset(down, 0, sizeof down); pthread_mutex_unlock(&note_lock);      /* asked for by name: tried at once */
    }
    int x, l = at_home(service_of(HEAR, &x)), s = at_home(service_of(SAY, &x));
    snprintf(out, cap, "listening: %s, speaking: %s", l ? "home" : "cloud", s ? "home" : "cloud");
    return 0;
}
/* The tool speech_service (tool_hooks), on whichever thread runs it: what is used now, after a change to WHERE when given */
int speech_choice(const char *where, char *out, size_t cap)
{
    const int mine = conf_need();
    if (!conf.t) { snprintf(out, cap, "the settings could not be read"); return -1; }
    int rc = speech_use(where, out, cap);
    if (mine) conf_free();
    return rc;
}

/* ---------------------------------------------------------------- what a model and a voice are called */

/* Names are the settings', else the catalog's first suggestion, and go to the service as they are.  Which it has, and until
 * when, it says itself: in its list of models (direct_models.c), or by refusing one */
struct names names_suggested(int part, int o)
{
    struct names n;
    usual_of(part, o, "model", n.model, sizeof n.model); usual_of(part, o, "voice", n.voice, sizeof n.voice);
    return n;
}
struct names names_set(int part, int o)
{
    struct names n, usual = names_suggested(part, o); int e = entry_of(part, o);
    conf_str(e, "model", usual.model, n.model, sizeof n.model); conf_str(e, "voice", usual.voice, n.voice, sizeof n.voice);
    return n;
}
/* What another model is to be like: at a service that has a suggestion of its own that, else the one that was chosen.  And always
 * that for thinking: who chose a large or a small one meant it, and pays for it */
struct names names_like(int part, int o) { return part != THINK && its_own(part, o) ? names_suggested(part, o) : names_set(part, o); }
const int part_does[] = { [THINK] = DOES_THINK, [LIVE] = DOES_LIVE };
/* MODEL, or another like LIKE when its last day has come */
void model_lasting(const char *base, const char *like, int part, char model[100])
{
    char ends[11], other[100];
    if (model_ends(base, model, ends) && model_like(base, like, part_does[part], 0, other, sizeof other)) memcpy(model, other, sizeof other);
}
/* What O's service is asked for now: what it took the last time in the place of a name it did not have; and in the place of a
 * model whose last day has come, another */
struct names names_now(int part, int o)
{
    struct names n = names_set(part, o); use_id id; char base[256];
    use_id_of((struct use){ part_names[part], o }, id); service_url(&conf, o, base, sizeof base);
    pthread_mutex_lock(&tried_lock);
    int i = tried_at(id);
    if (i >= 0 && tried[i].instead.model[0]) memcpy(n.model, tried[i].instead.model, sizeof n.model);
    if (i >= 0 && tried[i].instead.voice[0]) memcpy(n.voice, tried[i].instead.voice, sizeof n.voice);
    if (!strcmp(n.voice, UNNAMED)) n.voice[0] = 0;
    pthread_mutex_unlock(&tried_lock);
    model_lasting(base, names_like(part, o).model, part, n.model);
    return n;
}
/* Into VOICE, the one that the AI that answers now has of its own at O's service ("voices" in its route: address, voice).  0, and
 * VOICE stays: it has none, or the service refused it, and then it speaks with the usual one until the next save */
__thread int speaker;                /* that AI's route; 0: the Echo speaks for itself */
struct voice_gone voice_gone[VOICES_GONE];      /* note_lock: each is a voice at one service; the oldest gives way */
static int gone_at(const char *at, const char *voice)       /* note_lock */
{
    for (int i = 0; i < VOICES_GONE; i++) if (voice_gone[i].voice[0] && !strcmp(voice_gone[i].voice, voice) && !strcmp(voice_gone[i].at, at)) return i;
    return -1;
}
int own_voice(int o, char voice[64])
{
    char at[256], own[64]; int gone;
    if (!conf_str(json_get(&conf, speaker, "voices"), service_url(&conf, o, at, sizeof at), "", own, sizeof own)[0]) return 0;
    pthread_mutex_lock(&note_lock); gone = gone_at(at, own) >= 0; pthread_mutex_unlock(&note_lock);
    if (!gone) memcpy(voice, own, sizeof own);
    return !gone;
}
void voice_went(int o, const char *voice)
{
    static int next; char at[256]; service_url(&conf, o, at, sizeof at);
    pthread_mutex_lock(&note_lock);
    if (gone_at(at, voice) < 0) { struct voice_gone *g = &voice_gone[next++ % VOICES_GONE]; snprintf(g->at, sizeof g->at, "%s", at); snprintf(g->voice, sizeof g->voice, "%s", voice); }
    pthread_mutex_unlock(&note_lock);
}
void names_forget(int part, int o)   /* a test asks for what is set, whatever was refused before */
{
    use_id id; use_id_of((struct use){ part_names[part], o }, id);
    pthread_mutex_lock(&tried_lock); int i = tried_at(id); if (i >= 0) memset(&tried[i].instead, 0, sizeof tried[i].instead); pthread_mutex_unlock(&tried_lock);
}
