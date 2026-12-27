/* What a live service sends that has to be kept (src/hassmic/live.c), under ASan, without a connection: the user's words, bit by bit and more than there is
 * room for, and tools asked for faster than they run */
#include "../../src/hassmic/live.c"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); abort(); } } while (0)

/* in the place of the files that a conversation needs */
const struct live_service live_gemini, live_openai;
long long tls_now_ms(void) { return 1000; }
void stretch_begin(struct stretch *s, int rate, int ch) { (void)s; (void)rate; (void)ch; }
static int whole(const char *s) { size_t n = strlen(s), k = 0; while (k < n) { size_t l = (s[k] & 0x80) == 0 ? 1 : (s[k] & 0xe0) == 0xc0 ? 2 : (s[k] & 0xf0) == 0xe0 ? 3 : 4; for (size_t i = 1; i < l; i++) if ((s[k + i] & 0xc0) != 0x80) return 0; k += l; } return 1; }
static void again(void) { pthread_mutex_lock(&mu); reset(); s.phase = TALK; pthread_mutex_unlock(&mu); }

int main(void)
{
    again(); live_heard("Turn it", ""); live_heard(" off", ""); CHECK(!strcmp(s.words, "Turn it off") && !strcmp(turn_no(1)->q, "Turn it off") && s.words_new);
    for (int shift = 0; shift < 4; shift++) {
        again(); live_heard(&"aaa"[3 - shift], ""); for (int i = 0; i < 300; i++) live_heard(i % 2 ? "\xe3\x81\x82" : "\xf0\x9f\x98\x80", "");
        CHECK(strlen(s.words) > sizeof s.words - 5 && whole(s.words) && whole(turn_no(1)->q));
        again(); char many[1300]; int n = shift; memset(many, 'a', sizeof many); for (; n + 3 < 1299; n += 3) memcpy(many + n, "\xe3\x81\x82", 3); many[n] = 0;
        live_heard(many, ""); CHECK(strlen(s.words) > sizeof s.words - 4 && whole(s.words));
    }

    again();                                /* one tool takes its time, and the service asks for more and more */
    for (int i = 0; i < 2000; i++) { char id[20]; snprintf(id, sizeof id, "%d", i); live_tool(id, "x", ""); if (i % 2) live_tools_go(); }
    int run = 0; for (int i = 0; i < s.jobs; i++) run += s.job[i].args != NULL;
    CHECK(run == JOBS && s.jobs > 4 * JOBS && s.jobs < 1000 && s.given == s.jobs && s.job[s.jobs - 1].last && !strcmp(s.job[JOBS].id, "16"));
    pthread_mutex_lock(&mu); reset(); pthread_mutex_unlock(&mu);
    puts("direct_live: ok");
    return 0;
}
