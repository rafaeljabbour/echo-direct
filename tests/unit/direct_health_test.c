/* Which speech services are down (src/hassmic/direct_health.c), under ASan: marked, answering again, and more of them one after another than there is room for */
#include "../../src/hassmic/direct_health.c"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); abort(); } } while (0)

/* in the place of direct_conf.c: an entry's address */
__thread struct json conf; static const char *const at[] = { "http://a", "http://b", "http://c", "http://d", "http://e" };
const char *service_url(const struct json *j, int obj, char *out, size_t cap) { (void)j; snprintf(out, cap, "%s", at[obj]); return out; }
static int downs(void) { int k = 0; for (int i = 0; i < 5; i++) k += is_down(i) << i; return k; }

int main(void)
{
    CHECK(!downs() && !health_mark(at[0], 1, 60) && !downs());      /* nothing is known: all are well */
    CHECK(health_mark(at[0], 0, 60) && downs() == 1 && health_rests(at[0]) && !health_rests(at[1]) && !health_mark(at[0], 0, 0) && downs() == 1 && !health_rests(at[0]));
    /* the second one comes and goes: the first is down all the time */
    for (int i = 0; i < 9; i++) { CHECK(health_mark(at[1], 0, 60) && downs() == 3); CHECK(health_mark(at[1], 1, 60) && downs() == 1); }
    CHECK(health_mark(at[1], 0, 60) && health_mark(at[2], 0, 60) && health_mark(at[3], 0, 60) && downs() == 15);
    CHECK(health_mark(at[4], 0, 60) && downs() & 16 && __builtin_popcount((unsigned)downs()) == 4);        /* (a fifth: one makes room) */
    for (int i = 0; i < 5; i++) health_mark(at[i], 1, 0);
    CHECK(!downs());
    puts("direct_health: ok");
    return 0;
}
