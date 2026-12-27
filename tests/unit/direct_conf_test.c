/* What the settings say (src/hassmic/direct_conf.c), under ASan: whose key goes to which address, an entry's own key, the files of before 26 December 2026
 * that had the keys in the entries, which AI a sentence names, and what the page calls an entry.  No service is asked: the catalog and the kinds of
 * service are stand-ins. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../src/hassmic/direct.h"
#include "../../src/hassmic/direct_conf.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); abort(); } } while (0)

/* in the place of direct_catalog.c, ai.c, speech.c and direct_wire.c */
#define OPENAI "https://api.openai.com/v1"
#define CLAUDE "https://api.anthropic.com/v1"
#define HOME "http://192.168.1.5:8000/v1"
const char *catalog_url(const char *service, char *out, size_t cap) { snprintf(out, cap, "%s", strcmp(service, "anthropic") ? OPENAI : CLAUDE); return out; }
const char *catalog_at(const char *api, const char *base, const char *job, char out[20]) { (void)api; (void)job; snprintf(out, 20, "%s", !strcmp(base, OPENAI) ? "openai" : !strcmp(base, CLAUDE) ? "claude" : "other"); return out; }
const char *catalog_name(const char *service, const char *job, const char *what, char *out, size_t cap) { snprintf(out, cap, "%s/%s/%s", service, job, what); return out; }
static const struct model_list models_ai, models_speech;
static char kind[24]; static struct ai_service ai = { .api = kind, .list = &models_ai }; static struct speech_service speech;
const char *ai_api(const char *api) { return strcmp(api, "anthropic") ? "openai" : api; }
const struct ai_service *ai_at(const char *api, const char *base) { (void)base; snprintf(kind, sizeof kind, "%s", api); return &ai; }
const struct speech_service *speech_at(const char *base) { (void)base; return &speech; }
int direct_home_url(const char *u) { return strstr(u, "://192.168.") != NULL; }

static char dir[] = "/tmp/conf-XXXXXX";
static int settings(const char *text)        /* written and read */
{
    char p[300]; state_path(p, sizeof p, "direct.json");
    FILE *f = fopen(p, "w"); CHECK(f); fputs(text, f); fclose(f);
    return conf_load();
}
static int route(int n) { int i = 0; JSON_EACH(&conf, json_get(&conf, 0, "routes"), r) if (i++ == n) return r; abort(); }
static const char *key(int o) { static char k[KEY_MAX]; return service_key(o, k, sizeof k); }
static const char *url(int o) { static char u[256]; return service_url(&conf, o, u, sizeof u); }
static const char *label(int o) { static char l[20]; return own_label(o, l, sizeof l); }
/* the AI that TEXT names among the routes, the second one where it names none: its number, and what is left to ask */
static const char *rest;
static int names(const char *text) { int r = route_of(text, route(1), &rest), i = 0; while (route(i) != r) i++; return i; }

int main(void)
{
    char v[300], p[300]; struct use u[USES]; CHECK(mkdtemp(dir)); setenv("HASSMIC_STATE", dir, 1);

    /* no file, or one that is not an object: no settings */
    CHECK(conf_load() == -1 && !conf.t && settings("[1]") == -1 && !conf.t && settings("{\"routes\":") == -1 && !conf.t);
    direct_place(v, sizeof v); CHECK(!v[0]);
    /* nothing set: listening and speaking go to OpenAI all the same, without a key */
    CHECK(!settings("{}") && conf_uses(&conf, u) == 2 && !strcmp(u[0].as, "listen") && u[0].o == -1 && !strcmp(u[1].as, "speak") && !strcmp(url(-1), OPENAI) && !key(-1)[0]);

    CHECK(!settings(
        "{\"version\":1,\"rev\":\"r1\",\"place\":\"Springfield\",\"prompt\":\"\","
        "\"listen\":{\"api\":\"openai\",\"language\":\"en\",\"backup\":{\"api\":\"openai\",\"url\":\"" HOME "//\"}},"
        "\"speak\":{\"api\":\"openai\",\"voice\":\"v\",\"own\":\"aa11\"},"
        "\"routes\":["
        "{\"title\":\"Smart\",\"api\":\"openai\",\"model\":\"m-1\",\"names\":[\"smart\",\"my friend\"],\"live\":{\"on\":true,\"service\":\"openai\",\"wake\":\"computer\",\"always\":true}},"
        "{\"title\":\"Claude\",\"api\":\"anthropic\",\"model\":\"c-1\",\"names\":[\"Claude\"],\"live\":{\"on\":false,\"service\":\"gemini\",\"always\":true}},"
        "{\"title\":\"Home\",\"api\":\"openai\",\"url\":\"" HOME "\",\"model\":\"h-1\",\"names\":[\"home\"]}],"
        "\"keys\":[{\"url\":\"" OPENAI "\",\"key\":\"key-openai\"},{\"url\":\"" CLAUDE "\",\"key\":\"key-claude\"},{\"url\":\"" OPENAI "\",\"own\":\"aa11\",\"key\":\"key-second\"}],"
        "\"connections\":[{\"title\":\"House\",\"url\":\"https://tools.example/mcp\",\"key\":\"t\"}]}\n"));
    const int smart = route(0), claude = route(1), home = route(2), listen = json_get(&conf, 0, "listen"), backup = json_get(&conf, listen, "backup"), speak = json_get(&conf, 0, "speak");

    /* all that is asked of a service: each AI, its live conversation where it has one, then listening and speaking with their second ones */
    static const char *const as[] = { "ai", "live", "ai", "live", "ai", "listen", "listen", "speak" }; const int o[] = { smart, smart, claude, claude, home, listen, backup, speak };
    CHECK(conf_uses(&conf, u) == 8); for (int i = 0; i < 8; i++) CHECK(!strcmp(u[i].as, as[i]) && u[i].o == o[i] && !strcmp(part_names[part_of(as[i])], as[i]));
    /* where each goes: the catalog's address for its kind, or its own without the slashes at its end */
    CHECK(!strcmp(url(smart), OPENAI) && !strcmp(url(claude), CLAUDE) && !strcmp(url(home), HOME) && !strcmp(url(backup), HOME) && !strcmp(url(listen), OPENAI));
    CHECK(!at_home(smart) && at_home(home) && at_home(backup) && !at_home(speak));
    /* a key is its address's: all that goes there has it, nothing else does; an entry's own one is found by its label */
    CHECK(!strcmp(key(smart), "key-openai") && !strcmp(key(listen), "key-openai") && !strcmp(key(claude), "key-claude") && !key(home)[0] && !key(backup)[0]);
    CHECK(!strcmp(key(speak), "key-second") && !strcmp(label(speak), "aa11") && !label(smart)[0] && !label(home)[0]);
    CHECK(key_at(&conf, CLAUDE, v, sizeof v) == 1 && !strcmp(v, "key-claude") && key_at(&conf, "https://nowhere.example", v, sizeof v) == 0 && !v[0]);
    CHECK(own_key(&conf, "aa11", OPENAI, v, sizeof v) == 1 && !strcmp(v, "key-second") && !own_key(&conf, "aa11", CLAUDE, v, sizeof v) && !v[0] && !own_key(&conf, "bb22", OPENAI, v, sizeof v));

    /* what an entry says, or the usual; the catalog's names for its service, and for a live conversation's, which is named in the entry */
    CHECK(!strcmp(conf_str(listen, "language", "", v, sizeof v), "en") && !strcmp(conf_str(home, "effort", "low", v, sizeof v), "low") && !strcmp(conf_str(0, "prompt", "usual", v, sizeof v), "usual"));
    CHECK(!strcmp(id_in_catalog(THINK, smart, v), "openai") && !strcmp(id_in_catalog(THINK, home, v), "other") && its_own(THINK, smart) && !its_own(THINK, home) && its_own(LIVE, home));
    CHECK(!strcmp(usual_of(THINK, claude, "model", v, sizeof v), "claude/think/model") && !strcmp(usual_of(HEAR, listen, "model", v, sizeof v), "openai/listen/model"));
    CHECK(entry_of(THINK, claude) == claude && entry_of(LIVE, claude) == json_get(&conf, claude, "live") && !strcmp(usual_of(LIVE, claude, "voice", v, sizeof v), "gemini/live/voice"));
    CHECK(ai_of(claude) == &ai && !strcmp(ai.api, "anthropic") && speech_of(speak) == &speech && model_list_of(speak) == &models_ai);
    speech.list = &models_speech; CHECK(model_list_of(speak) == &models_speech); speech.list = NULL;
    /* live conversations count while they are switched on */
    CHECK(live_of(smart) == json_get(&conf, smart, "live") && live_of(claude) == -1 && live_of(home) == -1 && live_flag(smart, "always") && !live_flag(claude, "always") && !live_flag(smart, "nothing"));

    /* which AI a sentence names: its first words, case and punctuation aside, after "Alexa", "hey" and "ask"; a name alone is the question itself */
    CHECK(names("Claude, what time is it?") == 1 && !strcmp(rest, "what time is it?"));
    CHECK(names("Smart: what time is it?") == 0 && !strcmp(rest, "what time is it?"));
    CHECK(names("Alexa, ask MY FRIEND... how are you") == 0 && !strcmp(rest, "how are you"));
    CHECK(names("hey home lights off") == 2 && !strcmp(rest, "lights off"));
    CHECK(names("Home.") == 2 && !strcmp(rest, "Home."));
    CHECK(names("smartphone prices") == 1 && !strcmp(rest, "smartphone prices"));       /* "smart" is not "smartphone" */
    CHECK(names("my friendly dog") == 1 && names("What does Smart say?") == 1 && names("") == 1 && names("ask") == 1 && !strcmp(rest, "ask"));
    CHECK(!strcmp(after_name("Smart, tell me", "smart"), "tell me") && !*after_name("my  FRIEND!", "My friend") && !after_name("my", "my friend") && !after_name("anything", "...") && !strcmp(word_start(" ... well"), "well"));

    /* what the page calls an entry */
    CHECK(conf_entry("listen") == listen && conf_entry("speak") == speak && conf_entry("listen-backup") == backup && conf_entry("speak-backup") == -1);
    CHECK(conf_entry("0") == smart && conf_entry("2") == home && conf_entry("3") == -1 && conf_entry("live-1") == claude && conf_entry("x") == -1 && conf_entry("") == -1);
    CHECK(conf_entry("connection-0") == json_first(&conf, json_get(&conf, 0, "connections")) && conf_entry("connection-1") == -1);

    /* a thread that may have none loads them, and says so */
    direct_place(v, sizeof v); CHECK(!strcmp(v, "Springfield") && !conf.t);
    CHECK(conf_need() == 1 && conf.t && conf_text && conf_need() == 0); conf_free(); CHECK(!conf.t && !conf_text);

    /* until 2026-12-26 each entry had its key in itself: the first one for an address is the service's, another is its entry's own */
    CHECK(!settings(
        "{\"version\":1,\"listen\":{\"api\":\"openai\",\"key\":\"k-speech\"},\"speak\":{\"api\":\"openai\",\"key\":\"k-speech\"},\"routes\":["
        "{\"title\":\"A\",\"api\":\"openai\",\"key\":\"k-first\",\"model\":\"m\",\"names\":[\"a\"]},"
        "{\"title\":\"B\",\"api\":\"openai\",\"key\":\"k-other\",\"model\":\"m\",\"names\":[\"b\"]},"
        "{\"title\":\"C\",\"api\":\"anthropic\",\"key\":\"k-claude\",\"model\":\"m\",\"names\":[\"c\"]},"
        "{\"title\":\"D\",\"api\":\"openai\",\"model\":\"m\",\"names\":[\"d\"]}]}\n"));
    CHECK(key_at(&conf, OPENAI, v, sizeof v) && !strcmp(v, "k-first") && !strcmp(key(route(0)), "k-first") && !label(route(0))[0]);
    CHECK(!strcmp(key(route(1)), "k-other") && !strcmp(label(route(1)), "1") && !strcmp(key(route(2)), "k-claude") && !label(route(2))[0]);
    CHECK(!strcmp(key(route(3)), "k-first") && !label(route(3))[0]);       /* (one without: the service's) */
    CHECK(!strcmp(key(json_get(&conf, 0, "listen")), "k-speech") && !strcmp(label(json_get(&conf, 0, "listen")), "4") && !strcmp(label(json_get(&conf, 0, "speak")), "5"));
    CHECK(own_key(&conf, "1", OPENAI, v, sizeof v) && !strcmp(v, "k-other") && !own_key(&conf, "9", OPENAI, v, sizeof v) && !own_key(&conf, "2", OPENAI, v, sizeof v));

    /* what a save takes of what the page sends: a string that fits, on one line; a key, an address or a name without spaces and in ASCII */
    struct json j = { 0 }; static const char sent[] = "{\"a\":\"1234567\",\"b\":\"12345678\",\"c\":null,\"d\":7,\"e\":\"two words\",\"f\":\"two\\tcolumns\",\"g\":\"caf\\u00e9\",\"h\":\"\"}";
    CHECK(!json_parse(&j, sent, strlen(sent)));
    CHECK(!conf_take(&j, 0, "a", 1, v, 8) && !strcmp(v, "1234567") && conf_take(&j, 0, "b", 1, v, 8) == -1 && !v[0] && !conf_take(&j, 0, "c", 1, v, 8) && !v[0] && !conf_take(&j, 0, "none", 1, v, 8) && !v[0]);
    CHECK(conf_take(&j, 0, "d", 0, v, 8) == -1 && !conf_take(&j, 0, "e", 0, v, 20) && !strcmp(v, "two words") && conf_take(&j, 0, "e", 1, v, 20) == -1 && !conf_take(&j, 0, "f", 0, v, 20) && !strcmp(v, "two columns"));
    CHECK(!conf_take(&j, 0, "g", 0, v, 20) && !strcmp(v, "caf\xc3\xa9") && conf_take(&j, 0, "g", 1, v, 20) == -1 && !conf_take(&j, 0, "h", 1, v, 8) && !v[0]);
    json_free(&j);

    /* a state file is read whole or not at all (direct_state.h) */
    size_t n; char *t = state_read("none", &n); CHECK(!t && !n && errno == ENOENT);
    state_path(p, sizeof p, "direct.json"); FILE *f = fopen(p, "w"); fclose(f); t = state_read("direct.json", &n); CHECK(t && !n && !*t && conf_load()); free(t);
    f = fopen(p, "w"); fwrite("a\0b", 1, 3, f); fclose(f); t = state_read("direct.json", &n); CHECK(t && n == 3 && !memcmp(t, "a\0b", 4)); free(t);
    CHECK(!truncate(p, STATE_MOST)); t = state_read("direct.json", &n); CHECK(t && n == STATE_MOST && !t[n]); free(t);
    CHECK(!truncate(p, STATE_MOST + 1)); t = state_read("direct.json", &n); CHECK(!t && !n && errno == EFBIG);
    unlink(p); CHECK(!mkdir(p, 0700)); t = state_read("direct.json", &n); CHECK(!t && !n && errno); rmdir(p);

    conf_free(); rmdir(dir);
    puts("direct_conf: ok");
    return 0;
}
