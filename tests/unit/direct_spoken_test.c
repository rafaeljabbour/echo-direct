/* direct_spoken.c: what an AI writes, as a voice is to say it; and a long text in pieces */
#include "direct_spoken.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static void is(const char *written, const char *want)
{
    struct buf b = { 0 }; char *exact = strdup(written); spoken(&b, exact);       /* (its very size: ASan sees a byte read past it) */
    if (strcmp(b.p ? b.p : "", want)) { printf("BAD  %s\n  is   %s\n  want %s\n", written, b.p ? b.p : "", want); bad = 1; }
    buf_free(&b); free(exact);
}
static void same(const char *s) { is(s, s); }
/* S in pieces of MOST: these, with bars between */
static void cuts(const char *s, size_t most, const char *want)
{
    struct buf b = { 0 }; char *exact = strdup(s); const char *p = exact; size_t n;
    while ((n = spoken_piece(p, most))) {
        if (n > most) { printf("BAD  %zu bytes of %zu\n", n, most); bad = 1; }
        if (b.n) puts_(&b, "|");
        put(&b, p, n); p += n; while (*p == ' ') p++;
    }
    if (strcmp(b.p, want)) { printf("BAD  pieces of %zu\n  is   %s\n  want %s\n", most, b.p, want); bad = 1; }
    buf_free(&b); free(exact);
}
/* The same for a screen: all of it, and so far */
static void seen(const char *written, const char *want, const char *sure)
{
    struct buf b = { 0 }, c = { 0 }; char *exact = strdup(written); spoken_lines(&b, exact); size_t n = spoken_lines_so_far(&c, exact);
    if (strcmp(b.p ? b.p : "", want) || n != strlen(sure) || memcmp(c.p ? c.p : "", sure, n)) { printf("BAD  shown %s\n  is   %s\n  want %s\n  so far %.*s\n", written, b.p ? b.p : "", want, (int)n, c.p ? c.p : ""); bad = 1; }
    buf_free(&b); buf_free(&c); free(exact);
}
/* Of WRITTEN, this is sure while more of it may come */
static void sure(const char *written, const char *want)
{
    struct buf b = { 0 }; char *exact = strdup(written); size_t n = spoken_so_far(&b, exact);
    if (n != strlen(want) || memcmp(b.p ? b.p : "", want, n)) { printf("BAD  so far %s\n  is   %.*s\n  want %s\n", written, (int)n, b.p ? b.p : "", want); bad = 1; }
    buf_free(&b); free(exact);
}
/* However S grows, what was sure stays.  How much of it was in the end */
static size_t grows(const char *s)
{
    struct buf all = { 0 }, b = { 0 }; size_t most = 0; spoken(&all, s);
    for (size_t n = 1; n <= strlen(s); n++) {
        if (((unsigned char)s[n] & 0xc0) == 0x80) continue;
        char *part = strndup(s, n); size_t k = spoken_so_far(&b, part);
        if (k < most && b.n >= most) k = most;      /* (a mark that opens may hide what was sure before) */
        if (k == all.n + 1 && b.p[all.n] == '.') k--;        /* (a stop before a last line that came to nothing) */
        if (k > all.n || (k && memcmp(all.p, b.p, k))) { printf("BAD  sure of [%.*s] after [%s], but [%s] is [%s]\n", (int)k, b.p, part, s, all.p ? all.p : ""); bad = 1; free(part); break; }
        most = k; free(part);
    }
    buf_free(&all); buf_free(&b);
    return most;
}
static int utf8(const char *s, size_t n)
{
    for (size_t i = 0; i < n; ) {
        unsigned char c = (unsigned char)s[i++]; int k = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        if (c >= 0x80 && c < 0xc0) return 0;
        while (k--) if (i >= n || ((unsigned char)s[i++] & 0xc0) != 0x80) return 0;
    }
    return 1;
}

int main(void)
{
    seen("## Shopping\n\n- **milk**\n- eggs\n", "Shopping\nmilk\neggs", "Shopping\nmilk\neggs"); seen("Three. Two *is", "Three. Two *is", "Three."); seen("1. Whisk\n2. Rest", "1. Whisk\n2. Rest", "1. Whisk");
    seen("```\na = 1\nb\n```\nDone.", "a = 1\nb\nDone.", "a = 1\nb"); seen("", "", "");
    /* marks */
    is("It is **four**. \U0001f600 - [source](https://x.org)", "It is four. - source");
    is("*Yes*, a **very *good* one** and ***this*** too, __really__, _so_ it is.", "Yes, a very good one and this too, really, so it is.");
    is("**Note:** one. **bold *both***", "Note: one. bold both"); is("Use `ls -l *.c` and ``a`b``.", "Use ls -l *.c and a`b.");
    is("Now ~~5~~ 4 euros.", "Now 4 euros."); is("\\*as it is\\* and a\\_b", "*as it is* and a_b");
    is("\u8fd9\u662f**\u91cd\u70b9**\u5185\u5bb9\u3002", "\u8fd9\u662f\u91cd\u70b9\u5185\u5bb9\u3002"); is("\u092f\u0939 **\u091c\u093c\u0930\u0942\u0930\u0940** \u0939\u0948\u0964", "\u092f\u0939 \u091c\u093c\u0930\u0942\u0930\u0940 \u0939\u0948\u0964");
    is("\uc774\uac83\uc740 **\uc911\uc694**\ud569\ub2c8\ub2e4.", "\uc774\uac83\uc740 \uc911\uc694\ud569\ub2c8\ub2e4.");
    /* lines */
    is("# Pancakes\n\nYou need:\n- 2 eggs\n- **milk**\n* [ ] flour!\n\nMix it.\n---\n1. Heat the pan\n2. Pour", "Pancakes. You need: 2 eggs. milk. flour! Mix it. 1. Heat the pan. 2. Pour");
    is("## Closed ##\r\nIt is \"4\".\r\nEasy.", "Closed. It is \"4\". Easy."); is("> He said\n> so.", "He said so."); is("Roses are red\nViolets are blue\n\nThe end", "Roses are red Violets are blue. The end");
    is("Run:\n```sh\nmake *all* # now\n```\nDone.", "Run: make *all* # now. Done.");
    is("| Day | High |\n|---|:--:|\n| Mon | 3.5 |", "Day, High. Mon, 3.5"); is("  \u2022 one\n  \u2022 two", "one. two");
    /* addresses */
    is("See https://www.example.org/a_b?c=(d).", "See example.org."); is("(at http://10.0.0.5:8080/x)", "(at 10.0.0.5)"); is("Go to <https://x.org/y> now", "Go to x.org now"); is("www.example.com, please", "example.com, please");
    is("[Python (language)](https://en.wikipedia.org/wiki/Python_(language) \"Title\"), and ![a cat](cat.png)", "Python (language), and a cat"); is("[https://x.org/long](https://x.org/long)", "x.org"); is("\u898b\u3066https://x.org/a\u3002\u306f\u3044", "\u898b\u3066x.org\u3002\u306f\u3044");
    is("**[Bold](https://x.org)**: yes", "Bold: yes");
    /* pictures */
    is("Hi \U0001f44b\U0001f3fd! Fine \U0001f468\u200d\U0001f469\u200d\U0001f467 \u2764\ufe0f.", "Hi! Fine."); is("Press 1\ufe0f\u20e3 now \u2705 \U0001f1e8\U0001f1e6 \u27a1\ufe0f go", "Press 1 now go"); is("\U0001f44d", "");
    /* what is no mark */
    same("2 * 3 * 4 is 24, and 2*3*4 too."); same("5 - 3 = 2"); same("I like C# and F\u266f, #1 and #2."); same("Sagittarius A* and B* and M*A*S*H"); same("The * and the * key"); same("5* here, 4* there"); same("*NSYNC and E*TRADE");
    same("snake_case and my_other_var, _ alone"); same("3.5 <3 x > y"); same("a\u0304 \u0939\u093f\u0928\u094d\u200d\u0926\u0940 \u0645\u06cc\u200c\u062e\u0648\u0627\u0647\u0645 \u4f60\u597d\u3002 \u0445*\u0439 \u0438 \u043f*\u0446"); same("20 \u00b0C \u2192 68 \u00b0F, \u00bd, 50 % \u2013 \u20ac3"); same("array[0](x), [sic] (see there), a ~ b ~ c");
    same("me@example.org and x.org"); same("rock`n`roll"); same("-5 degrees"); same("#1 is good"); same("What? No!"); same("**"); same("["); same("\\"); same("Is it?");
    is("", ""); is(" \n ", ""); is("\xf0\x9f", "\xf0\x9f"); is("[[[[", "[[[["); is("```", ""); is("|", "|"); is("#", "#"); is("- ", "-");
    /* pieces */
    cuts("One. Two. Three.", 100, "One. Two. Three."); cuts("One is here. Two is \"there.\" Three!", 30, "One is here. Two is \"there.\"|Three!"); cuts("It is 3.5 at x.org now, no?", 14, "It is 3.5 at|x.org now, no?");
    cuts("\u4f60\u597d\u3002\u4e16\u754c\u5f88\u5927\u3002\u518d\u89c1", 18, "\u4f60\u597d\u3002|\u4e16\u754c\u5f88\u5927\u3002|\u518d\u89c1"); cuts("\u4e00\u4e8c\u4e09\u56db\u4e94", 7, "\u4e00\u4e8c|\u4e09\u56db|\u4e94"); cuts("\u4e00\u4e8c\uff0c\u4e09\u56db\u4e94", 12, "\u4e00\u4e8c\uff0c|\u4e09\u56db\u4e94");
    cuts("\u092f\u0939 \u090f\u0915 \u0939\u0948\u0964 \u0926\u094b \u0939\u0948\u0964", 30, "\u092f\u0939 \u090f\u0915 \u0939\u0948\u0964|\u0926\u094b \u0939\u0948\u0964"); cuts("\u0647\u0644 \u0647\u0630\u0627\u061f \u0646\u0639\u0645\u06d4", 20, "\u0647\u0644 \u0647\u0630\u0627\u061f|\u0646\u0639\u0645\u06d4"); cuts("abcdefghij", 4, "abcd|efgh|ij");
    /* every text in pieces of every size is whole again, and no character is cut */
    static const char *const all[] = { "Dr. Smith had 3.5 z.B. eggs... \"Why?\" he said. \U0001f600 Then, nothing", "\u4f60\u597d\u3002\u201c\u4e16\u754c\uff01\u201d\u5f88\uff0c\u5927", "\u092f\u0939 \u0939\u0948\u0964\u0926\u094b \u0964", "\u0647\u0644\u061f \u0646\u0639\u0645." };
    for (size_t i = 0; i < 4; i++) for (size_t most = 4; most < 90; most++) {
        const char *p = all[i]; size_t n;
        while ((n = spoken_piece(p, most))) { if (n > most || !utf8(p, n)) { printf("BAD  text %zu, pieces of %zu\n", i, most); bad = 1; } p += n; }
        if (*p) { printf("BAD  something is left\n"); bad = 1; }
        n = spoken_words(all[i], most); if (n > strlen(all[i]) || !utf8(all[i], n)) { printf("BAD  words of %zu at %zu\n", i, most); bad = 1; }
    }
    /* broken text has pieces too: a service that takes less than all of it would be asked for all of it for ever */
    char broken[200]; memset(broken, 0x8d, sizeof broken - 1); broken[sizeof broken - 1] = 0;
    if (spoken_piece(broken, 50) != 50 || spoken_words(broken, 100) != 100) { printf("BAD  broken text\n"); bad = 1; }
    /* where a cut answer goes on: with the sentence that was cut, a number's point is no end, and the first sentence from its start */
    const char *three = "It costs 3.5 dollars. The fox said no! And then?";
    const size_t first = strlen("It costs 3.5 dollars."), second = strlen("It costs 3.5 dollars. The fox said no!");
    if (spoken_sentences(three, 5) || spoken_sentences(three, 10) || spoken_sentences(three, first - 1)) { printf("BAD  cut in the first sentence\n"); bad = 1; }
    for (size_t n = first + 2; n < second; n++) if (strncmp(three + spoken_sentences(three, n) + strspn(three + spoken_sentences(three, n), " "), "The fox", 7)) { printf("BAD  cut in the second sentence at %zu: %zu\n", n, spoken_sentences(three, n)); bad = 1; }
    if (spoken_sentences(three, 999) > strlen(three) || spoken_sentences("", 5)) { printf("BAD  cut after the end\n"); bad = 1; }
    /* a text that is still being written */
    sure("Once upon a time there was a fox. He", "Once upon a time there was a fox."); sure("There was a fox. ", ""); sure("There was a fox", ""); sure("Ask Dr. Smith or go on 3. Then", ""); sure("He is \"here!\" And", "He is \"here!\"");
    sure("It is **very good. Really", ""); sure("It is **very good. Really** nice. So", "It is very good. Really nice."); sure("See [the shop. It", ""); sure("Take 2 * 3 there. Then", ""); sure("Take 2 * 3 there.\nThen", "Take 2 * 3 there.");
    sure("# Pancakes\n\nYou", "Pancakes."); sure("One line. Two lines\n| Day. Night | High", "One line."); sure("- some milk\n- some eggs", "some milk."); sure("\u4f60\u597d\u3002\u4e16", "\u4f60\u597d\u3002"); sure("\u4f60\u597d\u3002", "");
    static const char *const grown[] = { "# Milk\n\nYou need it. Buy **2** liters today! \U0001f600 See [the shop. Now](https://x.org/a). Then *go. Home* again.\n\n- one thing\n- two things\n\nShall I go on?",
        "| Day | High |\n|---|:--:|\n| Mon. Tue | 3.5 |\nThat is all. Really.\n```sh\nmake. all\n```\nDone there. ~~Not. This~~ But that.", "\u4f60\u597d\u3002\u201c\u4e16\u754c\uff01\u201d\u5f88\uff0c\u5927\u3002\u518d\u89c1" };
    for (size_t i = 0; i < 3; i++) if (grows(grown[i]) < strlen(grown[i]) / 3) { printf("BAD  too little of text %zu was sure\n", i); bad = 1; }
    static const char *const bits[] = { "*", "**", "_", "`", "```", "[", "](x.org)", "~~", "\n", "\n\n", " ", " ", "- ", "1. ", "# ", "|", "|-|\n", "> ", "---", "\\", "!", ". ", ". ", "? ", "Word", "word", "long words", "Dr", "3.5", "https://x.org/a", "<", ">", "\"", ")", "\U0001f600", "\u3002", "\u4f60" }; unsigned dice = 7;
    for (int i = 0; i < 3000 && !bad; i++) {
        char t[200] = ""; for (int k = 0; k < 14; k++) strcat(t, bits[(dice = dice * 1103515245 + 12345) / 65536 % (sizeof bits / sizeof *bits)]);
        grows(t);
    }
    /* rubbish, every end of it: nothing is read past it, and it comes to an end */
    static const char some[] = "*_`~[]()<>#|-\\ \nab1.:/!\xe2\x9d\xa4\xef\xb8\x8f\xf0\x9f\x98\x80http://w"; unsigned seed = 1;
    for (int i = 0; i < 60000; i++) {
        char t[60]; size_t n = (seed = seed * 1103515245 + 12345) / 65536 % (sizeof t - 1);
        for (size_t k = 0; k < n; k++) t[k] = some[(seed = seed * 1103515245 + 12345) / 65536 % (sizeof some - 1)];
        t[n] = 0; struct buf b = { 0 }; char *exact = strdup(t); spoken(&b, exact); free(exact); buf_free(&b);
    }
    if (bad) return 1;
    puts("direct_spoken: ok");
    return 0;
}
