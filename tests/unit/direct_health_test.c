/* Which services are down (src/hassmic/direct_health.c), under ASan: marked, answering again, with another key, and more of them one after another than there is room for */
#include "../../src/hassmic/direct_health.c"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); abort(); } } while (0)

/* in the place of direct_conf.c: an entry's address and key */
#define MANY (USES + 1)
__thread struct json conf; static const char *key = "K";
const char *service_url(const struct json *j, int obj, char *out, size_t cap) { (void)j; snprintf(out, cap, "http://%d", obj); return out; }
const char *service_key(int o, char *out, size_t cap) { (void)o; snprintf(out, cap, "%s", key); return out; }
/* (an AI's: its model tells it from another one at the same address) */
static const char *model = "m";
const char *const part_names[] = { "listen", "speak", "ai", "live" }, *const conf_fields[FIELDS_KNOWN + 1] = { 0 };
int part_of(const char *as) { int i = 0; while (strcmp(as, part_names[i])) i++; return i; }
int entry_of(int part, int o) { (void)part; return o; }
const char *usual_of(int part, int o, const char *what, char *out, size_t cap) { (void)part; (void)o; (void)what; snprintf(out, cap, "%s", model); return out; }
const char *conf_str(int obj, const char *k, const char *def, char *out, size_t cap) { (void)obj; (void)k; snprintf(out, cap, "%s", def); return out; }
const struct speech_service *speech_of(int o) { (void)o; abort(); }
static int mark(int o, int well, int s) { return health_mark(HEAR, o, well, s); }
static int downs(void) { int k = 0; for (int i = 0; i < MANY; i++) k += is_down(HEAR, i); return k; }

int main(void)
{
    CHECK(!downs() && !mark(0, 1, 60) && !downs());      /* nothing is known: all are well */
    CHECK(mark(0, 0, 60) && downs() == 1 && is_down(HEAR, 0) && health_rests(HEAR, 0) && !health_rests(HEAR, 1) && !mark(0, 0, 0) && downs() == 1 && !health_rests(HEAR, 0));
    CHECK(is_down(SAY, 0));                              /* listening and speaking fail as one */
    key = "L"; CHECK(!downs()); key = "K"; CHECK(downs() == 1);
    CHECK(!is_down(THINK, 0) && health_mark(THINK, 1, 0, 60) && health_rests(THINK, 1) && !is_down(HEAR, 1));      /* an AI is another service than the voice at its address */
    model = "n"; CHECK(!is_down(THINK, 1)); model = "m"; CHECK(health_mark(THINK, 1, 1, 0) && !is_down(THINK, 1));
    /* the second one comes and goes: the first is down all the time */
    for (int i = 0; i < 2 * MANY; i++) { CHECK(mark(1, 0, 60) && downs() == 2); CHECK(mark(1, 1, 60) && downs() == 1 && is_down(HEAR, 0)); }
    for (int i = 1; i < USES; i++) CHECK(mark(i, 0, 60) && downs() == i + 1);
    CHECK(mark(USES, 0, 60) && is_down(HEAR, USES) && downs() == USES);        /* (one too many: one makes room) */
    for (int i = 0; i < MANY; i++) mark(i, 1, 0);
    CHECK(!downs());
    puts("direct_health: ok");
    return 0;
}
