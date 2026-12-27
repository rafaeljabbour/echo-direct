/* What the settings page asks of direct mode: POST /api/direct, a word or two and what they are about.  web.c has the login, opens
 * what is sealed and writes the answer, so a new kind of request is a function and a row here.
 *
 *   "save <hex>"      the settings as JSON, sealed (they hold keys); what it changed is tested.  "rev" as GET gave it; 409: something
 *                     else was saved since
 *   "test <what>"     listen, speak, an AI's number, live-<its number> or connection-<number>, in the background: GET has the outcome; calendar-<number>, before the answer
 *   "speech home" | "speech cloud" | "speech saved"   which speech service comes first
 *   "plan {...}"      a reminder or routine, as the AIs set one: "text", "at", "repeat" (direct_repeat.h), "carry_out"; with "alarm": true an alarm; with "number" and "kind" it changes that one, as change_timer does (direct_plans.c)
 *   "cancel <number>"   a timer, alarm, reminder or routine ("timers" of GET); 0: all
 *   "ring stop" | "ring snooze"   what rings now
 *   "remember <text>" | "forget <number>"   what the AIs are told with every question ("notes" of GET, direct_notes.c); 0: all
 *   "list ..."        what stands on the lists (direct_lists.c lists_page)
 *   "calendar add <hex>"   {title, url}, sealed as "save" is; read before it is kept (direct_calendar.c) | "calendar remove <title>"
 *   "trust <host:port> <fingerprint>" | "untrust <host:port>"   the certificate a server at home showed last ("certs" of GET, trust.h)
 *   "update look" | "update install"   the newest version on the channel "Online updates" (update.c): "update" of GET has how it goes
 *   "disconnect"      the phones connected by Bluetooth let go (a2dp_leave_now)
 *   "copy"            all that "save" sets goes to the other Echos of the network, sealed -> peers_give()
 *   "wake <id>"       the wake word ("wake" of GET)
 *   "pairing"         this Echo's Sendspin pairing token, for Music Assistant, as a secret; direct mode only: with Home Assistant that
 *                     hands it over (proto_esphome.c)
 *   "learn on" | "learn off"   the AI keeps facts by itself once a conversation is over ("learns")
 *   "past on" | "past off" | "past forget"   questions and answers are kept to be looked up (direct_past.c, "past"); off deletes them
 *   "serve on" | "serve off"   other programs may use the Echo (direct_serve.c); on: the token, as a secret
 *   "serve code"      a program connects itself with it, once and soon ("connect" there): as a secret; it switches "serve" on
 *   "serve forget <name>"   one that did ("programs" of GET) is let go, its connection with it
 *   "connect direct" | "connect ha"   how the Echo answers; it starts again */
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "a2dp.h"
#include "ai.h"
#include "core.h"
#include "direct.h"
#include "direct_ask.h"
#include "direct_buf.h"
#include "direct_calendar.h"
#include "direct_catalog.h"
#include "direct_conf.h"
#include "direct_fault.h"
#include "direct_health.h"
#include "direct_limit.h"
#include "direct_lists.h"
#include "direct_mcp.h"
#include "direct_models.h"
#include "direct_notes.h"
#include "direct_past.h"
#include "direct_peers.h"
#include "direct_plans.h"
#include "direct_run.h"
#include "direct_serve.h"
#include "direct_speed.h"
#include "direct_trust.h"
#include "direct_try.h"
#include "direct_usage.h"
#include "json.h"
#include "live.h"
#include "sendspin.h"
#include "speech.h"
#include "statefile.h"
#include "update.h"
#include "../third_party/monocypher.h"

int direct_speech(const char *where)
{
    char p[300], w[16];
    if (strcmp(where, "home") && strcmp(where, "cloud") && strcmp(where, "saved")) return -1;
    state_path(p, sizeof p, "speech"); snprintf(w, sizeof w, "%s\n", where);
    return statefile_write(p, 0644, w, strlen(w)) ? -1 : 0;
}

/* ---------------------------------------------------------------- the status */

/* "tried": how U did last, null while nobody knows */
static void status_tried(struct buf *b, const char *key, struct use u)
{
    use_id id; char v[60]; use_id_of(u, id);
    puts_(b, ",\""); puts_(b, key); puts_(b, "\":");
    pthread_mutex_lock(&tried_lock);
    int i = tried_at(id);
    if (try_waits(id)) puts_(b, "{\"what\":\"trying\"}");
    else if (i < 0) puts_(b, "null");
    else { snprintf(v, sizeof v, "{\"ms\":%ld", tried[i].ms); puts_(b, v); put_pair(b, "what", troubles[tried[i].what].id); put_pair(b, "said", tried[i].said); puts_(b, "}"); }
    pthread_mutex_unlock(&tried_lock);
}

/* KEY: what U's service is asked for now, which may be something else than what is set */
static void status_now(struct buf *b, const char *key, struct use u)
{
    int part = part_of(u.as); struct names n = names_now(part, u.o); char url[256], ends[11];
    model_ends(service_url(&conf, u.o, url, sizeof url), n.model, ends);
    puts_(b, ",\""); puts_(b, key); puts_(b, "\":{\"model\":"); put_json(b, n.model);
    if (part != HEAR && part != THINK) put_pair(b, "voice", n.voice);
    if (ends[0]) put_pair(b, "ends", ends);
    puts_(b, "}");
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
    status_now(b, "now", u);
    status_tried(b, "tried", u);
}

static void put_update(struct buf *b)
{
    struct update_state u; update_get(&u);
    putf(b, "{\"newer\":%s,\"busy\":%s,\"percent\":%d,\"looked\":%s", update_newer(&u) ? "true" : "false", u.in_progress ? "true" : "false", (int)u.progress, u.url[0] ? "true" : "false");
    put_pair(b, "channel", update_channels[update_channel(-1)]); put_pair(b, "latest", u.latest); put_pair(b, "url", u.url); put_pair(b, "failed", u.failed ? u.summary : ""); put_pair(b, "source", update_source()); puts_(b, "}");
}

char *direct_status(void)
{
    struct buf b = { 0 }; char p[300], v[4096]; int n = 0;
    state_path(p, sizeof p, "direct.json");
    if (access(p, F_OK) || conf_load()) conf_free();
    if (direct_running()) models_look(0);
    puts_(&b, "{\"direct\":"); puts_(&b, direct_running() ? "true" : "false");
    put_pair(&b, "usual_prompt", ask_prompt);
    int any = conf.t != NULL;
    put_pair(&b, "rev", any ? conf_str(0, "rev", "", v, sizeof v) : "");
    put_pair(&b, "prompt", any ? conf_str(0, "prompt", "", v, sizeof v) : "");
    put_pair(&b, "zone", any ? conf_str(0, "zone", "", v, sizeof v) : ""); put_pair(&b, "place", any ? conf_str(0, "place", "", v, sizeof v) : "");
    int ring = any ? json_get(&conf, 0, "ring") : -1;
    puts_(&b, ",\"ring\":"); if (ring < 0) puts_(&b, "null"); else { puts_(&b, "{\"v\":1"); put_pair(&b, "home", conf_str(ring, "home", "", v, sizeof v)); put_pair(&b, "cloud", conf_str(ring, "cloud", "", v, sizeof v)); puts_(&b, "}"); }
    pthread_mutex_lock(&core_lock); int stuck = own_now.tries > 0; pthread_mutex_unlock(&core_lock);
    puts_(&b, ",\"own\":"); own_put(&b, stuck);
    puts_(&b, ",\"serves\":"); puts_(&b, serve_on() ? "true" : "false"); puts_(&b, ",\"programs\":"); serve_programs(&b, 0); puts_(&b, ",\"there\":"); serve_programs(&b, 1); putf(&b, ",\"joined\":%d", serve_joined());
    put_pair(&b, "wish", speech_wish() == 1 ? "home" : speech_wish() == 0 ? "cloud" : "");
    speed_put(&b);
    for (int i = 0; i < 2; i++) {
        int o = any ? json_get(&conf, 0, part_names[i]) : -1, k = any ? json_get(&conf, o, "backup") : -1;
        puts_(&b, i ? ",\"speak\":" : ",\"listen\":"); status_service(&b, (struct use){ part_names[i], o }); puts_(&b, at_home(o) ? ",\"home\":true" : ",\"home\":false");
        if (k >= 0) { puts_(&b, ",\"backup\":"); status_service(&b, (struct use){ part_names[i], k }); puts_(&b, at_home(k) ? ",\"home\":true}" : ",\"home\":false}"); }
        puts_(&b, "}");
    }
    puts_(&b, ",\"services\":"); catalog_put(&b);
    /* where the next request's speech goes, a service that is down now left out: as service_of() will choose */
    for (int i = 0; i < 2; i++) { int x; put_pair(&b, i ? "speaks" : "hears", any ? at_home(service_of(i, &x)) ? "home" : "cloud" : ""); }
    puts_(&b, ",\"notes\":"); notes_put(&b); puts_(&b, notes_learning(-1) ? ",\"learns\":true,\"past\":" : ",\"learns\":false,\"past\":"); past_put(&b); puts_(&b, ",\"lists\":"); lists_put(&b); puts_(&b, ",\"calendars\":"); calendars_put(&b); puts_(&b, ",\"certs\":"); certs_put(&b); peers_fresh(1); puts_(&b, ",\"echos\":["); peers_names(&b); putf(&b, "],\"known\":%d,\"update\":", peers_known()); put_update(&b); puts_(&b, ",\"usage\":"); usage_put(&b); puts_(&b, ",\"month\":"); usage_counts(&b, 1); puts_(&b, ",\"timers\":"); plans_items(&b); status_wake(&b);
    puts_(&b, ",\"routes\":[");
    if (any) JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) {
        int k = 0;
        if (n++) puts_(&b, ",");
        status_service(&b, (struct use){ "ai", r });
        if (json_get(&conf, r, "live") >= 0) { puts_(&b, ",\"live\":"); wire_raw(&b, &conf, json_get(&conf, r, "live")); status_now(&b, "live_now", (struct use){ "live", r }); status_tried(&b, "live_tried", (struct use){ "live", r }); }
        if (json_get(&conf, r, "voices") >= 0) { puts_(&b, ",\"voices\":"); wire_raw(&b, &conf, json_get(&conf, r, "voices")); }
        puts_(&b, ",\"names\":[");
        JSON_EACH(&conf, json_get(&conf, r, "names"), t) if (json_str(&conf, t, v, 64)) { if (k++) puts_(&b, ","); put_json(&b, v); }
        puts_(&b, "]}");
    }
    puts_(&b, "]");
    puts_(&b, ",\"connections\":"); mcp_status(&conf, &b);
    puts_(&b, ",\"trouble\":");
    pthread_mutex_lock(&note_lock);
    if (health_note.what == T_NONE) puts_(&b, "null");
    else {
        snprintf(v, sizeof v, "{\"ago_s\":%ld", (long)(mono() - health_note.at)); puts_(&b, v);
        put_pair(&b, "what", troubles[health_note.what].id); put_pair(&b, "who", health_note.who); put_pair(&b, "said", health_note.said); puts_(&b, "}");
    }
    puts_(&b, ",\"voices_gone\":[");         /* each [the service's address, the voice] */
    for (int i = 0, some = 0; i < VOICES_GONE; i++) if (voice_gone[i].voice[0]) { puts_(&b, some++ ? ",[" : "["); put_json(&b, voice_gone[i].at); puts_(&b, ","); put_json(&b, voice_gone[i].voice); puts_(&b, "]"); }
    puts_(&b, "]");
    pthread_mutex_unlock(&note_lock);
    puts_(&b, "}");
    conf_free();
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

char *direct_models(void)
{
    struct buf b = { 0 }; struct use u[USES]; char at[256], was[256]; int n = conf_load() ? 0 : conf_uses(&conf, u), k = 0;
    if (n) models_look(0);
    puts_(&b, "{");
    for (int i = 0, old; i < n; i++) {
        service_url(&conf, u[i].o, at, sizeof at);
        for (old = 0; old < i && strcmp(service_url(&conf, u[old].o, was, sizeof was), at); ) old++;
        if (old < i) continue;
        if (k++) puts_(&b, ",");
        put_json(&b, at); puts_(&b, ":"); models_put(&b, at);
    }
    puts_(&b, "}");
    conf_free();
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

char *direct_timers(void)
{
    struct buf b = { 0 }; peers_timers(&b);
    if (b.bad) { buf_free(&b); return NULL; }
    return b.p;
}

/* ---------------------------------------------------------------- a request by its words */

#define REFUSE(d, ...) snprintf((d)->err, sizeof (d)->err, __VA_ARGS__)
#define BAD "bad request"

/* Each gets the whole request ASK, or for a sealed one what was in it, and leaves D as it is when it is done and there is nothing to tell */
static void save_sent(const char *ask, struct direct_done *d) { if (direct_save(ask, d->err, sizeof d->err) == -2) d->code = 409; }
static void test(const char *ask, struct direct_done *d)
{
    char what[20]; int i;
    if (sscanf(ask, "test %19s", what) != 1) REFUSE(d, BAD);
    else if (sscanf(what, "calendar-%d", &i) == 1 ? calendar_try(i) : direct_try(what)) REFUSE(d, "there is nothing like that to test, or it is being tested");
}
static void speech(const char *ask, struct direct_done *d) { char what[20]; if (sscanf(ask, "speech %19s", what) != 1 || direct_speech(what)) REFUSE(d, BAD); }
static void speed(const char *ask, struct direct_done *d)
{
    const char *n = ask + 6;
    if (!*n || strspn(n, "0123456789") != strlen(n) || strlen(n) > 3 || speed_set(atoi(n))) REFUSE(d, "there is no such speed, or it could not be saved");
}
static void plan(const char *ask, struct direct_done *d) { plans_page(ask + 5, d->err, sizeof d->err); }
static void cancel(const char *ask, struct direct_done *d)
{
    const char *n = ask + 7;
    if (!isdigit((unsigned char)*n) || strspn(n, "0123456789") != strlen(n) || strlen(n) >= 10) REFUSE(d, BAD);
    else if (!plans_cancel(atoi(n))) REFUSE(d, "it is over already");
}
static void ring(const char *ask, struct direct_done *d)
{
    time_t then;
    if (!plans_ring(ask[6] == 'n' ? PLANS_SNOOZE_MIN : 0, &then)) REFUSE(d, "it is over already");
}
static void remember(const char *ask, struct direct_done *d)
{
    int number; const char *why = notes_add(ask + 9, &number);
    if (why) REFUSE(d, "%s", why);
}
static void forget(const char *ask, struct direct_done *d)
{
    char what[20];
    if (sscanf(ask, "forget %9[0-9]", what) != 1) { REFUSE(d, BAD); return; }
    if (!atoi(what)) direct_unlearn();
    if (!notes_forget(atoi(what))) REFUSE(d, "it is forgotten already");
}
static void list(const char *ask, struct direct_done *d) { lists_page(ask + 5, d->err, sizeof d->err); }
static void learn(const char *ask, struct direct_done *d)
{
    int on = ask[7] == 'n'; if (notes_learning(on) != on) REFUSE(d, "it could not be saved"); if (!on) direct_unlearn();
}
static void past(const char *ask, struct direct_done *d) { if (ask[5] == 'f' ? past_forget() : past_switch(ask[6] == 'n')) REFUSE(d, "it could not be saved"); }
static void calendar(const char *ask, struct direct_done *d) { calendar_add(ask, d->err, sizeof d->err); }
static void uncalendar(const char *ask, struct direct_done *d) { if (calendar_remove(ask + 16)) REFUSE(d, "it is gone already"); }
static void trust(const char *ask, struct direct_done *d) { certs_page(ask, d->err, sizeof d->err); }
static void update(const char *ask, struct direct_done *d)
{
    if (!direct_running() || update_channel(-1) == UPDATE_OFF) REFUSE(d, "online updates are off");
    else if (ask[7] == 'l') update_check();
    else { fprintf(stderr, "web: the newest version is to be installed\n"); update_install(); }
}
static void copy(const char *ask, struct direct_done *d) { (void)ask; if (!(d->json = direct_give())) { d->code = 503; REFUSE(d, "no memory"); } }
static void disconnect(const char *ask, struct direct_done *d) { (void)ask; if (a2dp_leave_now() < 0) REFUSE(d, "Bluetooth audio is not available"); }
static void pairing(const char *ask, struct direct_done *d)
{
    (void)ask;
    if (!direct_running() || !core_sendspin_port) { d->code = 404; REFUSE(d, "not found"); return; }
    sendspin_pairing_token(d->secret, sizeof d->secret); d->name = "pairing";
    fprintf(stderr, "web: the pairing token was shown on the settings page\n");
}
static void serve(const char *ask, struct direct_done *d)
{
    int on = ask[7] == 'n';
    if (serve_switch(on, d->secret)) { REFUSE(d, "the Echo could not save it"); return; }
    fprintf(stderr, "web: other programs may use this Echo: %s\n", on ? "yes, with a new token" : "no");
    if (on) d->name = "token";
}
static void serve_program(const char *ask, struct direct_done *d)
{
    if (!strcmp(ask, "serve code")) { if (serve_code(d->secret)) REFUSE(d, "the Echo could not save it"); else d->name = "code"; }
    else if (serve_forget(ask + 13)) REFUSE(d, "it is gone already");
    if (!d->err[0]) fprintf(stderr, "web: %s\n", d->name ? "a program may connect itself to this Echo, within ten minutes" : "a program that connected itself was let go");
}
static void wake(const char *ask, struct direct_done *d)
{
    int rc = direct_wake(ask + 5);
    if (rc) REFUSE(d, rc == -2 ? "that word starts a live conversation: choose another one for that first" : "this Echo has no such wake word");
}
static void connect_to(const char *ask, struct direct_done *d)
{
    int rc = direct_connect(ask[8] == 'd');
    if (rc) REFUSE(d, "%s", rc == -2 ? "add an AI first" : "the Echo could not be asked to start again");
}

enum { ALONE, MORE, SEALED };       /* the words are the whole request; more comes after them; and that is sealed */
static const struct kind { const char *words; void (*run)(const char *ask, struct direct_done *d); int then; } kinds[] = {
    { "save ", save_sent, SEALED }, { "test", test, MORE }, { "speech", speech, MORE }, { "speed ", speed, MORE },
    { "plan ", plan, MORE }, { "cancel ", cancel, MORE }, { "ring stop", ring, ALONE }, { "ring snooze", ring, ALONE },
    { "remember ", remember, MORE }, { "forget", forget, MORE }, { "list ", list, MORE },
    { "learn on", learn, ALONE }, { "learn off", learn, ALONE }, { "past on", past, ALONE }, { "past off", past, ALONE }, { "past forget", past, ALONE },
    { "calendar add ", calendar, SEALED }, { "calendar remove ", uncalendar, MORE }, { "trust ", trust, MORE }, { "untrust ", trust, MORE },
    { "update look", update, ALONE }, { "update install", update, ALONE }, { "copy", copy, ALONE }, { "disconnect", disconnect, ALONE },
    { "pairing", pairing, ALONE }, { "serve on", serve, ALONE }, { "serve off", serve, ALONE }, { "serve code", serve_program, ALONE }, { "serve forget ", serve_program, MORE }, { "wake ", wake, MORE },
    { "connect direct", connect_to, ALONE }, { "connect ha", connect_to, ALONE },
};
static const struct kind *kind_of(const char *ask)
{
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++)
        if (kinds[i].then == ALONE ? !strcmp(ask, kinds[i].words) : !strncmp(ask, kinds[i].words, strlen(kinds[i].words))) return &kinds[i];
    return NULL;
}
size_t direct_sealed(const char *ask) { const struct kind *k = kind_of(ask); return k && k->then == SEALED ? strlen(k->words) : 0; }
void direct_do(const char *ask, const char *opened, struct direct_done *d)
{
    const struct kind *k = kind_of(ask);
    if (k && k->then == SEALED) ask = opened;
    if (k && ask) k->run(ask, d); else REFUSE(d, BAD);
    if (d->err[0] && !d->code) d->code = 400;
}
