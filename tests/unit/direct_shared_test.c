/* The sets that all paired Echos have the same (src/hassmic/direct_shared.c), under ASan: several Echos in one program, each with a file of its
 * own.  What they become when one was off for long, when they are full, and what is made of a file of another version. */
#include <assert.h>
#include <stdarg.h>
#include "../../src/hassmic/direct_shared.c"

int clock_synced(void) { return 1; }
void put(struct buf *b, const void *d, size_t n) { if (b->n + n + 1 > b->cap) b->p = realloc(b->p, b->cap = 2 * (b->n + n + 1)); memcpy(b->p + b->n, d, n); b->n += n; b->p[b->n] = 0; }
void puts_(struct buf *b, const char *s) { put(b, s, strlen(s)); }
void put_json(struct buf *b, const char *s) { puts_(b, "\""); puts_(b, s); puts_(b, "\""); }
void putf(struct buf *b, const char *f, ...) { char t[501]; va_list a; va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a); puts_(b, t); }
void buf_free(struct buf *b) { free(b->p); memset(b, 0, sizeof *b); }

static struct shared a = SHARED("a", "lists", "lists", 0, ENTRIES_GONE), b = SHARED("b", "lists", "lists", 0, ENTRIES_GONE), c = SHARED("c", "lists", "lists", 0, ENTRIES_GONE);

/* X has all of Y, as direct_peers.c does it; GONE: also what is gone */
static void gets(struct shared *x, struct shared *y, int gone) { struct buf t = { 0 }; struct json j = { 0 }; shared_give(y, &t, NULL, -1, gone, 0); assert(!json_parse(&j, t.p, t.n)); shared_take(x, &j, 0); json_free(&j); buf_free(&t); }
static void join(struct shared *x, struct shared *y) { gets(x, y, 1); gets(y, x, 1); }
static int same(struct shared *x, struct shared *y) { char s[SHARED_SUM], t[SHARED_SUM]; shared_sum(x, s); shared_sum(y, t); return !strcmp(s, t); }
static int there_now(struct shared *s, const char *text) { int i = shared_find(s, text); return i >= 0 && !s->e[i].gone; }
static int many(struct shared *s) { int old; return shared_count(s, 0, 0, &old); }
static void fresh(struct shared *s, const char *file) { char p[300]; path_of(s, p, sizeof p); FILE *f = fopen(p, "w"); assert(f); fputs(file, f); fclose(f); s->n = s->loaded = 0; shared_open(s); shared_close(s); }
static void things(struct shared *s, const char *whose, int n, long long at) { struct buf t = { 0 }; for (int i = 0; i < n; i++) putf(&t, "%d@%lld %s %d\n", i + 1, at + i / 3, whose, i); fresh(s, t.p); buf_free(&t); }

int main(void)
{
    char dir[] = "/tmp/shared-XXXXXX", text[ENTRY_TEXT + 1]; assert(mkdtemp(dir)); setenv("HASSMIC_STATE", dir, 1);

    /* seven weeks of shopping while one is off */
    fresh(&a, "1@1000 shopping: birthday cake\n"); join(&a, &b); assert(there_now(&b, "Shopping: birthday cake") && same(&a, &b));
    shared_drop(&a, shared_find(&a, "shopping: birthday cake"));
    for (int i = 1; i < ENTRIES_GONE; i++) { snprintf(text, sizeof text, "shopping: thing %d", i); shared_add(&a, text, 0); shared_drop(&a, shared_find(&a, text)); }
    join(&a, &b); assert(!many(&a) && !many(&b) && same(&a, &b));
    puts("ok   one that was off while a thousand things went brings none of them back");

    /* full ones */
    things(&a, "Anna's", 150, 5000); things(&b, "Bruno's", 150, 5000); things(&c, "Cleo's", 150, 5000);
    for (int i = 0; i < 2; i++) { join(&a, &b); join(&b, &c); join(&a, &c); }
    assert(many(&a) == ENTRIES && same(&a, &b) && same(&b, &c));
    assert(!there_now(&a, "Anna's 0") && !there_now(&a, "Bruno's 1") && !there_now(&a, "Cleo's 2") && there_now(&a, "Anna's 149") && there_now(&a, "Bruno's 149") && there_now(&a, "Cleo's 149"));
    puts("ok   three with more than fits become the same: the oldest are left out");

    /* full of what is gone, all in the same second */
    struct buf t = { 0 }, u = { 0 }; char m[ENTRY_MARK];
    for (int i = 0; i < ENTRIES_GONE; i++) { snprintf(text, sizeof text, "x %d", i); mark(text, m); putf(&t, "1-@7000 %s\n", m); snprintf(text, sizeof text, "y %d", i); mark(text, m); putf(&u, "1-@7000 %s\n", m); }
    fresh(&a, t.p); fresh(&b, u.p); join(&a, &b); join(&a, &b); assert(a.n == ENTRIES_GONE && b.n == ENTRIES_GONE && same(&a, &b)); buf_free(&t); buf_free(&u);
    puts("ok   the marks of what is gone too");

    /* a file with two of one, which an older version left */
    mark("Tea.", m); snprintf(text, sizeof text, "1-@9000 %s\n2-@9000 %s\n3@8000 tea.\n4@9001 Milk\n", m, m); fresh(&a, text);
    assert(a.n == 2 && !there_now(&a, "Tea.") && there_now(&a, "milk")); snprintf(text, sizeof text, "4@9001 Milk\n1-@9000 %s\n", m); fresh(&b, text); assert(same(&a, &b));
    puts("ok   of two that are the same one is read, the later");

    /* one of an older version does not know the marks */
    fresh(&b, ""); gets(&b, &a, 0); assert(b.n == 1 && there_now(&b, "Milk"));
    puts("ok   what is gone is kept from one that would take the mark for a text");

    /* what is looked for may be longer than an entry: an AI names any item */
    char lengthy[ENTRY_TEXT + 60]; memset(lengthy, 'x', sizeof lengthy - 1); lengthy[sizeof lengthy - 1] = 0; assert(shared_find(&b, lengthy) < 0);
    puts("ok   a text longer than any entry is not there");
    for (const char *f = "abc"; *f; f++) { snprintf(text, sizeof text, "%s/%c", dir, *f); remove(text); }
    return remove(dir) != 0;
}
