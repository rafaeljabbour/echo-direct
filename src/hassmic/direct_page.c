/* What the settings page asks of direct mode: POST /api/direct, a word or two and what they are about.  web.c has the login, opens
 * what is sealed and writes the answer, so a new kind of request is a function and a row here.
 *
 *   "save <hex>"      the settings as JSON, sealed (they hold keys); what it changed is tested.  "rev" as GET gave it; 409: something
 *                     else was saved since
 *   "test <what>"     listen, speak, an AI's number, live-<its number> or connection-<number>, in the background: GET has the outcome; calendar-<number>, before the answer
 *   "speech home" | "speech cloud" | "speech saved"   which speech service comes first
 *   "plan {...}"      a reminder or routine, as the AIs set one: "text", "at", "repeat", "carry_out"; with "alarm": true an alarm; with "number" and "kind" it changes that one, as change_timer does (direct_plans.c)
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
 *   "connect direct" | "connect ha"   how the Echo answers; it starts again */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "a2dp.h"
#include "core.h"
#include "direct.h"
#include "direct_calendar.h"
#include "direct_lists.h"
#include "direct_notes.h"
#include "direct_past.h"
#include "direct_plans.h"
#include "direct_serve.h"
#include "direct_trust.h"
#include "sendspin.h"
#include "update.h"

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
    { "save ", save_sent, SEALED }, { "test", test, MORE }, { "speech", speech, MORE },
    { "plan ", plan, MORE }, { "cancel ", cancel, MORE }, { "ring stop", ring, ALONE }, { "ring snooze", ring, ALONE },
    { "remember ", remember, MORE }, { "forget", forget, MORE }, { "list ", list, MORE },
    { "learn on", learn, ALONE }, { "learn off", learn, ALONE }, { "past on", past, ALONE }, { "past off", past, ALONE }, { "past forget", past, ALONE },
    { "calendar add ", calendar, SEALED }, { "calendar remove ", uncalendar, MORE }, { "trust ", trust, MORE }, { "untrust ", trust, MORE },
    { "update look", update, ALONE }, { "update install", update, ALONE }, { "copy", copy, ALONE }, { "disconnect", disconnect, ALONE },
    { "pairing", pairing, ALONE }, { "serve on", serve, ALONE }, { "serve off", serve, ALONE }, { "wake ", wake, MORE },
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
