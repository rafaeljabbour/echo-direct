/* The Echo's own sentences (src/hassmic/direct_own.c), under ASan: the list itself, places filled, what is taken of an AI's answer, and what a restart,
 * another language and a changed sentence make of it. */
#include <assert.h>
#include "../../src/hassmic/direct_own.c"

static char out[1000];
static const char *say(enum own what, const char *a, const char *b) { return own_say(out, sizeof out, what, a, b); }
#define IS(what, a, b, words) do { if (strcmp(say(what, a, b), words)) { fprintf(stderr, "%d: %s\n", __LINE__, out); abort(); } } while (0)
static int takes(const char *key, const char *t)    /* that translation of one sentence */
{
    struct buf b = { 0 }; puts_(&b, "{"); put_json(&b, key); puts_(&b, ":"); put_json(&b, t); puts_(&b, "}");
    int n = own_take(spoken_now, b.p); buf_free(&b); return n;
}
static int task(int most, struct json *j, struct buf *ask, struct buf *about)
{
    char l[20]; buf_free(ask); buf_free(about); json_free(j); int n = own_task(most, about, ask, l);
    assert(!strcmp(l, spoken_now) && !json_parse(j, ask->p, ask->n) && json_len(j, 0) == n); return n;
}
static void state(const char *want) { struct buf b = { 0 }; own_put(&b, 0); assert(!strcmp(b.p, want)); buf_free(&b); }
static void restart(const char *l) { own_want(""); own_want(l); }

int main(void)
{
    char dir[] = "/tmp/own-XXXXXX", p[300], was[100]; struct json j = { 0 }; struct buf ask = { 0 }, about = { 0 }; assert(mkdtemp(dir)); setenv("HASSMIC_STATE", dir, 1);

    /* the list: each sentence is fit for itself, short enough for four times its bytes in another script, with two different places at most */
    for (int i = 1; i < OWN_COUNT; i++) {
        const char *e = list[i].english, *one = strchr(e, '{'), *two = NULL; assert(fits(e, e) && strlen(e) <= OWN_MAX / 4 && !strchr(e, '%'));
        for (const char *s = one; s; s = strchr(s + 1, '{')) if (strncmp(s, one, place_at(one))) { assert(!two || !strncmp(s, two, place_at(two))); two = s; }
    }
    IS(OWN_TIMER_DONE, "pasta", NULL, "Your pasta timer is done."); IS(OWN_REMINDER, "tea", NULL, "Here's your reminder: tea. Again: tea."); IS(OWN_FROM_ROOM, "Kitchen", "Come!", "From Kitchen: Come!");
    IS(OWN_NONE, "x", NULL, ""); IS(OWN_AI_REACH, NULL, NULL, "Sorry, I can't reach  right now."); IS(OWN_TIMER_DONE, "{name} %s %n", NULL, "Your {name} %s %n timer is done.");
    IS(OWN_ALARM_NAME, "a\xff", NULL, "Your alarm: a\xff.");
    for (size_t cap = 1; cap < 40; cap++) { char *t = malloc(cap); own_say(t, cap, OWN_ALARM_NAME, "\u00e9\u0639\U0001f600", NULL); assert(strlen(t) < cap); for (const char *s = t; *s; s += letter(s)) assert(letter(s)); free(t); }

    /* English costs nothing */
    assert(own_want("") == 0 && own_want("en") == 0 && own_want("en-US") == 0 && own_want("EN_gb") == 0 && own_want("English") == 0 && task(9, &j, &ask, &about) == 0); state("{\"language\":\"\",\"state\":\"ready\"}");
    assert(own_want("enm") > 0 && own_want("es") == OWN_COUNT - 1); state("{\"language\":\"es\",\"state\":\"preparing\"}");

    /* an answer: in a frame, in another order, with more than was asked */
    assert(own_take("es", "Claro:\n```json\n{\"FROM_ROOM\":\"{message}, dicen desde {room}\",\"TIMER_DONE\":\"Listo: {timer}.\",\"XX\":\"y\",\"NO_HELP\":5}\n```") == 2);
    IS(OWN_FROM_ROOM, "Cocina", "Ven", "Ven, dicen desde Cocina"); IS(OWN_TIMER_DONE, "pasta", NULL, "Listo: pasta."); IS(OWN_NO_HELP, NULL, NULL, "Sorry, I can't help with that.");
    assert(own_take("fr", "{\"NO_HELP\":\"Non.\"}") == 0 && own_take("es", "") == 0 && own_take("es", "}{") == 0 && own_take("es", "{\"NO_HELP\":\"No") == 0 && own_take("es", "[]") == 0);

    /* one that is bad stays English, alone */
    static const char *const bad[] = { "", "   ", "Hola.", "{name} {x}", "{name", "name}", "{name} }", "{{name}}", "{}", "{name} %s", "{name} 100%", "{name} \xff", "{name} \xc3", "{name} \xed\xa0\x80", "{name} \xc0\xaf", "{name}\x7f", "{Name}", "{nombre}" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) if (takes("AI_REACH", bad[i])) { fprintf(stderr, "taken: %s\n", bad[i]); abort(); }
    char much[2000] = "{name} "; memset(much + 7, 'a', 1500); assert(!takes("AI_REACH", much)); much[300] = 0; assert(!takes("AI_REACH", much));
    assert(!takes("REMINDER", "Recuerda: {reminder}.") && !takes("FROM_ROOM", "{message}") && takes("REMINDER", "{reminder}. {reminder}. Otra vez: {reminder}.") && takes("AI_CERT", "{name} no. Nada a {name}.") && !takes("AI_CERT", "{name}, otra."));

    /* those that are left, some at a time, and one that fails holds up no other */
    int left = own_want("es"); assert(left == OWN_COUNT - 1 - 4 && task(5, &j, &ask, &about) == 5 && json_get(&j, 0, "TIMER_DONE") < 0 && strstr(about.p, "\"es\"") == NULL && strstr(about.p, "code es.") && strstr(about.p, "Listo: {timer}."));
    json_str(&j, json_first(&j, 0), was, sizeof was); assert(task(5, &j, &ask, &about) == 5 && json_get(&j, 0, was) < 0);
    int seen = 0; for (int i = 0; i < left; i++) { assert(task(1, &j, &ask, &about) == 1); seen += json_get(&j, 0, was) >= 0; } assert(seen == 1);
    while (task(7, &j, &ask, &about)) assert(own_take("es", ask.p) > 0);        /* (an AI that gives them back as they were) */
    state("{\"language\":\"es\",\"state\":\"ready\"}");

    /* kept; for that language; and only as long as the English is the same */
    restart("es"); assert(own_want("es") == 0); IS(OWN_TIMER_DONE, "pasta", NULL, "Listo: pasta."); own_want("en"); IS(OWN_TIMER_DONE, "pasta", NULL, "Your pasta timer is done."); assert(own_want("de") == OWN_COUNT - 1);
    state_path(p, sizeof p, "direct-own.json"); FILE *f = fopen(p, "r"); char *all = calloc(1, 65536), *at; assert(fread(all, 1, 65535, f)); fclose(f);
    assert((at = strstr(all, "Your {timer} timer"))); at[0] = 'y'; assert((at = strstr(all, "{reminder}. {reminder}"))); at[1] = 'R'; f = fopen(p, "w"); fputs(all, f); fclose(f);
    restart("es"); assert(own_want("es") == 2); IS(OWN_TIMER_DONE, "tea", NULL, "Your tea timer is done."); IS(OWN_REMINDER, "tea", NULL, "Here's your reminder: tea. Again: tea.");
    for (size_t n = strlen(all); n; n -= n > 97 ? 97 : n) { f = fopen(p, "w"); fwrite(all, 1, n - 1, f); fclose(f); restart("es"); assert(own_want("es") >= 2); }

    /* words that end a ring: the whole of what was said, after the wake word or without it; an AI's are bounded, and never the wake word */
    own_want(""); assert(own_ends("Be quiet!", "Alexa") && own_ends("Alexa, be QUIET.", "Alexa") && own_ends("off", "") && own_ends("Stop the alarm", "Echo") && !own_ends("", "") && !own_ends("Alexa", "Alexa"));
    assert(!own_ends("be", "") && !own_ends("is it off", "") && !own_ends("be quiet please", "") && !own_ends("quiet, silence", "") && !own_ends("Echo, off", "Alexa") && !own_ends("aus", ""));
    own_want("de"); char many[OWN_MAX] = "Ruhe, aus\xe3\x80\x81 h\xc3\xb6r auf\xef\xbc\x8c still\xd8\x8c x, \xc3\xa9, , ,alexa, Alexa aus, "; size_t ml = strlen(many); memset(many + ml, 'w', 41); strcpy(many + ml + 41, ",w1,w2,w3,w4,w5,w6,w7,w8,ende,w9,w10");
    assert(takes("RING_ENDS", many) && own_ends("Aus!", "Alexa") && own_ends("Alexa, Ruhe", "Alexa") && own_ends("H\xc3\xb6r auf.", "") && own_ends("hor auf", "") && own_ends("still", "") && own_ends("w5", "") && own_ends("alexa", "") && own_ends("Alexa aus", "Computer"));
    memset(was, 'w', 41); was[41] = 0;
    assert(!own_ends("x", "") && !own_ends("\xc3\xa9", "") && !own_ends("", "") && !own_ends("Alexa", "Alexa") && !own_ends(was, "") && !own_ends("w6", "") && !own_ends("ende", "") && !own_ends("be quiet", "") && !own_ends("aus Ruhe", ""));
    free(all); own_want(""); json_free(&j); buf_free(&ask); buf_free(&about); remove(p); remove(dir);
    puts("direct_own: ok");
    return 0;
}
