/* The names that the service for listening is told (src/hassmic/direct_known.c), under ASan: each once, whatever its capitals, taking turns, and what a stranger
 * may have written: brackets, control characters, half a list, far too much. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/hassmic/direct_known.h"

static const char *a, *b_; static int many;
static int one(struct buf *b) { puts_(b, a); return 1; }
static int two(struct buf *b) { puts_(b, b_); return 1; }
static int lots(struct buf *b) { for (int i = 0; i < many; i++) putf(b, "%s\"name %d\"", i ? "," : "", i); return many; }
static struct known k;
static void is(int line, const char *want)      /* all of them, "|" between */
{
    char got[KNOWN_MAX * (KNOWN_LONG + 2)] = ""; known_now(&k);
    for (int i = 0; i < k.n; i++) { if (i) strcat(got, "|"); strcat(got, k.name[i]); }
    if (strcmp(got, want)) { fprintf(stderr, "%d: \"%s\", not \"%s\"\n", line, got, want); abort(); }
}
#define IS(want) is(__LINE__, want)

int main(void)
{
    static names_fn *const both[] = { one, two }, *const rich[] = { lots, one };
    known_now(&k); if (k.n) abort();        /* before anybody said who has some */
    known_by(both, 2);
    a = "\"shop\",\"blog\",\"docs\""; b_ = "\"Kitchen\""; IS("shop|Kitchen|blog|docs");
    a = ""; IS("Kitchen");
    a = "\"Jarvis\",\"jarvis\",\"kitchen\""; IS("Jarvis|Kitchen");
    b_ = "";
    a = "\" a <b>{c}\\\\[d]  \",\"two\\r\\nlines\\u0007\",\"\",\" <> \",\"K\u00fcche\",\"\\u53f0\\u6240\""; IS("a b c d|two lines|K\u00fcche|\u53f0\u6240");
    a = "\"one two three four five\",\"one two three four five six\""; IS("one two three four five");
    a = "\"12345678901234567890123456789012345678901234567890\",\"123456789012345678901234567890123456789012345678901\""; IS("12345678901234567890123456789012345678901234567890");
    a = "1,null,{\"x\":\"y\"},[\"z\"],true,\"last\""; IS("last");
    b_ = "\"fine\""; a = "\"half a li"; IS("fine");         /* one that is broken takes no other along */
    a = "\"x\"],[\"y\""; IS("fine");
    many = 5000; a = "\"shop\""; known_by(rich, 2); known_now(&k);
    if (k.n != KNOWN_MAX || strcmp(k.name[0], "name 0") || strcmp(k.name[1], "shop") || strcmp(k.name[KNOWN_MAX - 1], "name 98")) abort();
    puts("direct_known: ok");
    return 0;
}
