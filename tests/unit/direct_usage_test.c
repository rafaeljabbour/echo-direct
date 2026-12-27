/* The month's numbers (src/hassmic/direct_usage.c), under ASan: what is counted, the usual wait for the first word and where it goes, a restart, the next month, a file from before
 * and one with rubbish in it, and that a version from before reads the new one.  The clock is the test's (--wrap). */
#include "../../src/hassmic/direct_usage.c"
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); abort(); } } while (0)

static time_t now = 1796000000; static int synced = 1;         /* 2026-11-29 */
time_t __wrap_time(time_t *t) { if (t) *t = now; return now; }
int clock_synced(void) { return synced; }

static const char *told(int each) { static struct buf b; b.n = 0; usage_counts(&b, each); return b.p; }
static const char *used_(void) { static struct buf b; b.n = 0; usage_put(&b); return b.p; }
static void restart(void) { loaded = n = bads = tooks = 0; lasts = 0; month[0] = 0; memset(&all, 0, sizeof all); }
static void file(const char *text) { char p[300]; state_path(p, sizeof p, "direct-usage"); FILE *f = fopen(p, "w"); CHECK(f); fputs(text, f); fclose(f); restart(); }
#define HAS(s, w) CHECK(strstr(s, w))

int main(void)
{
    char dir[] = "/tmp/usageXXXXXX", p[300], line[160]; CHECK(mkdtemp(dir)); setenv("HASSMIC_STATE", dir, 1); setenv("TZ", "UTC", 1); state_path(p, sizeof p, "direct-usage");

    /* a file from before: its AIs are there, and nothing is known of the rest */
    file("2026-11\n9 95 Two words\n4 0 7 Haiku\n");
    CHECK(!strcmp(used_(), "[{\"name\":\"Two words\",\"questions\":9,\"live_s\":95},{\"name\":\"7 Haiku\",\"questions\":4,\"live_s\":0}]"));
    CHECK(!strcmp(told(1), "{\"questions\":0,\"unanswered\":0,\"waited\":0,\"usual_first_word_ms\":[],\"failed\":[],\"wait_parts\":[],\"first\":[0,0,0,0,0,0],\"last\":[]}"));

    /* each edge belongs to the class below it */
    static const int ms[] = { 900, 1500, 1501, 2500, 4000, 6000, 10000, 10001 };
    for (int i = 0; i < 8; i++) usage_asked("7 Haiku", ms[i], i == 7, "ai", NULL);
    HAS(told(1), "\"questions\":8,\"unanswered\":0,\"waited\":1,\"usual_first_word_ms\":[2500,4000]"); HAS(told(1), "\"first\":[2,2,1,1,1,1],\"last\":[900,1500,1501,2500,4000,6000,10000,10001]");
    CHECK(!strstr(told(0), "first\":") && !strstr(told(0), "last"));
    HAS(used_(), "[{\"name\":\"7 Haiku\",\"questions\":12");
    usage_asked("7 Haiku", 3000, 0, "ai", NULL); usage_asked("7 Haiku", 3100, 0, "ai", NULL); HAS(told(0), "[3100,3100]");      /* ten: the middle one */

    /* a service that another one stood in for, and questions that nobody answered: their AI is not one that was used */
    usage_failed("listen", "busy"); usage_failed("ai", "key"); usage_asked(NULL, 0, 0, "ai", "key"); usage_asked(NULL, 0, 0, "speak", "down");
    HAS(told(0), "\"questions\":12,\"unanswered\":2");
    HAS(told(0), "[{\"part\":\"listen\",\"what\":\"busy\",\"times\":1,\"unanswered\":0},{\"part\":\"ai\",\"what\":\"key\",\"times\":1,\"unanswered\":1},{\"part\":\"speak\",\"what\":\"down\",\"times\":0,\"unanswered\":1}]");

    /* after a restart: all but the last waits, so the class is what is known */
    char was[600]; snprintf(was, sizeof was, "%s", strstr(told(0), "\"failed\"")); restart();
    HAS(told(0), was); HAS(told(1), "\"questions\":12,\"unanswered\":2,\"waited\":1,\"usual_first_word_ms\":[2500,4000]"); HAS(told(1), "\"first\":[2,2,3,1,1,1],\"last\":[]");

    /* the version from before reads of it what it knows, line by line as it did */
    FILE *f = fopen(p, "r"); long q, s; char name[80]; int those = 0, lines = 0;
    while (fgets(line, sizeof line, f)) { CHECK(strchr(line, '\n')); lines++; if (sscanf(line, "%ld %ld %79[^\n]", &q, &s, name) == 3) { those++; CHECK(!strcmp(name, "7 Haiku") || !strcmp(name, "Two words")); } }
    fclose(f); CHECK(those == 2 && lines == 8);

    /* 32 of the last are kept, the oldest go */
    for (int i = 1; i <= 40; i++) usage_asked("7 Haiku", i * 100, 0, "ai", NULL);
    HAS(told(1), "\"last\":[900,1000,"); HAS(told(1), ",4000]}"); HAS(told(0), "[2500,2500]");

    /* no time, no month: not counted.  The next month begins anew, its waits as they were */
    synced = 0; usage_asked("7 Haiku", 100, 0, "ai", NULL); usage_failed("ai", "busy"); synced = 1; HAS(told(0), "\"questions\":52,"); CHECK(!strstr(told(0), "\"part\":\"ai\",\"what\":\"busy\""));
    /* where the wait goes: what each part usually takes with each service, in the parts' order whatever came first.  One time that is far off counts for three
     * times the usual, so a service that hung once is not a slow one, and one that has become slow is known after a few questions */
    usage_took(USAGE_VOICE, "openai", 500); usage_took(USAGE_ANSWER, "7 Haiku", 900); usage_took(USAGE_PAUSE, "", 400); usage_took(USAGE_ANSWER, "Two words", 2000); usage_took(USAGE_ANSWER, "7 Haiku", 1100); usage_took(USAGE_PAUSE, "", -5);
    HAS(told(0), "\"wait_parts\":[{\"part\":\"end_of_request_pause\",\"usual_ms\":400,\"times\":1},{\"part\":\"ai_first_sentence\",\"by\":\"7 Haiku\",\"usual_ms\":950,\"times\":2},"
                 "{\"part\":\"ai_first_sentence\",\"by\":\"Two words\",\"usual_ms\":2000,\"times\":1},{\"part\":\"voice_first_sound\",\"by\":\"openai\",\"usual_ms\":500,\"times\":1}]");
    usage_took(USAGE_VOICE, "openai", 60000); HAS(told(0), "\"by\":\"openai\",\"usual_ms\":750,\"times\":2}");
    for (int i = 0; i < 14; i++) usage_took(USAGE_VOICE, "openai", 4000);
    HAS(told(0), "\"by\":\"openai\",\"usual_ms\":3927,\"times\":16}");

    now += 5 * 86400; HAS(told(1), "{\"questions\":0,\"unanswered\":0,\"waited\":0,\"usual_first_word_ms\":[2500,2500],\"failed\":[],\"wait_parts\":[{\"part\":\"end_of_request_pause\",\"usual_ms\":400,\"times\":1}"); CHECK(!strcmp(used_(), "[]"));
    HAS(told(1), "\"first\":[0,0,0,0,0,0]");      /* (a service is as fast in the next month) */
    /* written with the next question, and there after a restart; the version from before reads none of it as an AI */
    usage_asked("7 Haiku", 2000, 0, "ai", NULL); snprintf(was, sizeof was, "%s", strstr(told(0), "\"wait_parts\"")); *strstr(was, "]") = 0; restart(); HAS(told(0), was);
    f = fopen(p, "r"); those = lines = 0;
    while (fgets(line, sizeof line, f)) { CHECK(strchr(line, '\n')); lines += !strncmp(line, "took ", 5); those += sscanf(line, "%ld %ld %79[^\n]", &q, &s, name) == 3; }
    fclose(f); CHECK(those == 1 && lines == 4);

    /* rubbish, and more than there is room for */
    file("2026-12\nasked\nasked x\nfirst 1\nfailed 1 2 ai\nfailed 1 2 averyveryverylongpart andaverylongkindoftrouble\nasked 5 1\nnonsense\n\ntook\ntook 3\ntook 2 300 speech_to_text\ntook x 1 voice_first_sound home\n");
    HAS(told(0), "\"wait_parts\":[{\"part\":\"speech_to_text\",\"usual_ms\":300,\"times\":2}]");
    HAS(told(0), "\"questions\":5,\"unanswered\":1,\"waited\":0,\"usual_first_word_ms\":[0,1500]");
    for (int i = 0; i < 200; i++) { snprintf(name, sizeof name, "k%d", i); usage_failed("ai", name); usage_add(name, 1, 0); }
    CHECK(bads == FAILS && n == MOST); restart(); told(0); CHECK(bads == FAILS && n == MOST);
    for (int i = 0; i < 9; i++) usage_took(USAGE_ANSWER, "Kept", 800);
    for (int i = 0; i < 200; i++) { snprintf(name, sizeof name, "k%d", i); usage_took(USAGE_ANSWER, name, 100); }
    CHECK(tooks == TOOK); HAS(told(0), "\"by\":\"Kept\",\"usual_ms\":800,\"times\":9}"); HAS(told(0), "\"by\":\"k199\"");      /* (the least seen made room) */

    file("2026-12\n"); for (int i = 0; i < 3; i++) usage_asked("A", 20000, 0, "ai", NULL);
    HAS(told(0), "\"usual_first_word_ms\":[10000,0]");
    CHECK(!remove(p) && !rmdir(dir));
    puts("direct_usage: ok"); return 0;
}
