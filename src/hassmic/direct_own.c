/* What the Echo says by itself in direct mode, in the user's language.
 *
 * No translation is shipped.  The user's own AI translates the list once, in the background (proto_direct.c own_thread), and the result is kept in
 * state/direct-own.json: so any language works, and it is there when no AI can be reached, which is when most of these sentences are needed.  Each is kept with
 * the English it was made from, so after an update only what changed is asked for again.
 *
 * A sentence of an AI is only data here: it never is a printf format.  Its places are {words}, which are looked up in the English one. */
#include "direct_own.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "direct_match.h"
#include "json.h"
#include "direct_state.h"
#include "statefile.h"

#define OWN(key, english) [OWN_##key] = { #key, english },
static const struct { const char *key, *english; } list[OWN_COUNT] = { [OWN_NONE] = { "", "" },
#include "direct_own_words.h"
};
#undef OWN

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;       /* a leaf */
static char *said[OWN_COUNT], spoken_now[20];                   /* the translations, NULL: none; and their language, "" English */

/* ---------------------------------------------------------------- places */

/* The bytes of the {place} at S, 0: there is none */
static size_t place_at(const char *s) { size_t n = *s == '{' ? strcspn(s + 1, "{}") : 0; return n && s[n + 1] == '}' ? n + 2 : 0; }
static int count(const char *s, const char *place, size_t n) { int k = 0; for (; (s = strchr(s, '{')); s++) k += !strncmp(s, place, n); return k; }

/* The bytes of the character at S, 0: that is not UTF-8 */
static size_t letter(const char *s)
{
    const unsigned char *u = (const unsigned char *)s; size_t n = *u < 0x80 ? 1 : *u >= 0xc2 && *u < 0xe0 ? 2 : (*u & 0xf0) == 0xe0 ? 3 : *u >= 0xf0 && *u < 0xf5 ? 4 : 0;
    for (size_t i = 1; i < n; i++) if ((u[i] & 0xc0) != 0x80) return 0;
    if ((*u == 0xe0 && u[1] < 0xa0) || (*u == 0xed && u[1] >= 0xa0) || (*u == 0xf0 && u[1] < 0x90) || (*u == 0xf4 && u[1] >= 0x90)) return 0;
    return n;
}
/* T can be said for ENGLISH: whole letters, as long as a translation is, with the places of the English one, each at least as often, and no other */
static int fits(const char *english, const char *t)
{
    const size_t len = strlen(t);
    if (!t[strspn(t, " ")] || len >= OWN_MAX || len > 5 * strlen(english) + 20) return 0;
    for (size_t n; *t; t += n) if (!(n = letter(t)) || (unsigned char)*t < 0x20 || *t == 0x7f || *t == '%') return 0;
    t -= len;
    for (const char *s = t; (s = strpbrk(s, "{}")); s++) { size_t n = place_at(s); if (!n || !count(english, s, n)) return 0; s += n - 1; }
    for (const char *s = english; (s = strchr(s, '{')); s++) if (count(t, s, place_at(s)) < count(english, s, place_at(s))) return 0;
    return 1;
}

const char *own_say(char *out, size_t cap, enum own what, const char *a, const char *b)
{
    size_t o = 0; const char *english = list[what].english, *first = strchr(english, '{');
    pthread_mutex_lock(&lock);
    const char *s = said[what] ? said[what] : english, *in = NULL;     /* IN: what a place gets, while that is copied */
    while ((in && *in) || *s) {
        size_t n;
        if (in && !*in) { in = NULL; continue; }
        if (!in && (n = place_at(s))) { in = !strncmp(s, first, n) ? a : b; s += n; continue; }
        const char **from = in ? &in : &s;
        if (!(n = letter(*from))) n = 1;
        if (o + n >= cap) break;
        memcpy(out + o, *from, n); o += n; *from += n;
    }
    pthread_mutex_unlock(&lock);
    out[o] = 0;
    return out;
}

/* ---------------------------------------------------------------- words that end a ring */

#define RING_WORDS 16
#define RING_BYTES 40
/* HEARD is one of the household's words for ending a ring, and nothing but that: 1.  WAKE, the wake word, may stand before it.  Where they are an AI's
 * translation they are data like any of it: the first RING_WORDS count, each of two letters at least and RING_BYTES at most, none the wake word; and one
 * is the whole of what was said, so that none can mean everything */
int own_ends(const char *heard, const char *wake)
{
    static const char *const commas[] = { "\xe3\x80\x81", "\xef\xbc\x8c", "\xd8\x8c" };       /* 、 ， ، */
    char t[100], w[64], all[OWN_MAX], one[100], *s_, *c; int n = 0, hit = 0;
    fold(heard, t, sizeof t); fold(wake, w, sizeof w);
    const size_t k = strlen(w); const char *said_ = k && !strncmp(t, w, k) && t[k] == ' ' ? t + k + 1 : t;
    pthread_mutex_lock(&lock); snprintf(all, sizeof all, "%s", said[OWN_RING_ENDS] ? said[OWN_RING_ENDS] : list[OWN_RING_ENDS].english); pthread_mutex_unlock(&lock);
    for (size_t i = 0; i < sizeof commas / sizeof *commas; i++) while ((c = strstr(all, commas[i]))) memset(c, ',', strlen(commas[i]));
    for (char *p = strtok_r(all, ",", &s_); p && n < RING_WORDS && !hit; p = strtok_r(NULL, ",", &s_), n++) {
        int letters = 0; fold(p, one, sizeof one);
        for (const char *q = one; *q; q++) letters += *q != ' ' && ((unsigned char)*q & 0xc0) != 0x80;
        hit = letters >= 2 && strlen(one) <= RING_BYTES && strcmp(one, w) && !strcmp(one, said_);
    }
    return hit;
}

/* ---------------------------------------------------------------- the translations */

static int missing(void) { int n = 0; for (int i = 1; i < OWN_COUNT; i++) n += !said[i]; return spoken_now[0] ? n : 0; }
static int keep(int i, const char *t) { if (!fits(list[i].english, t)) return 0; char *new = strdup(t); if (new) { free(said[i]); said[i] = new; } return new != NULL; }
static void load(void)                      /* those of the language of now */
{
    char p[300], t[OWN_MAX + 8], *text = malloc(65536); struct json j = { 0 }; FILE *f; state_path(p, sizeof p, "direct-own.json");
    if (text && (f = fopen(p, "rb"))) {
        size_t n = fread(text, 1, 65535, f); fclose(f);
        if (!json_parse(&j, text, n) && json_streq(&j, json_get(&j, 0, "language"), spoken_now))
            for (int i = 1; i < OWN_COUNT; i++) {
                int pair = json_get(&j, json_get(&j, 0, "said"), list[i].key), was = json_first(&j, pair);
                if (json_type(&j, pair) == J_ARR && json_streq(&j, was, list[i].english) && json_str(&j, json_next(&j, pair, was), t, sizeof t)) keep(i, t);
            }
        json_free(&j);
    }
    free(text);
}
static void save(void)
{
    struct buf b = { 0 }; char p[300]; int n = 0; state_path(p, sizeof p, "direct-own.json");
    puts_(&b, "{\"language\":"); put_json(&b, spoken_now); puts_(&b, ",\"said\":{");
    for (int i = 1; i < OWN_COUNT; i++) if (said[i]) {
        puts_(&b, n++ ? ",\n" : "\n"); put_json(&b, list[i].key); puts_(&b, ":["); put_json(&b, list[i].english); puts_(&b, ","); put_json(&b, said[i]); puts_(&b, "]");
    }
    puts_(&b, "}}\n");
    if (b.bad || statefile_write(p, 0644, b.p, b.n)) fprintf(stderr, "direct: its own sentences are not saved\n");
    buf_free(&b);
}
int own_want(const char *language)
{
    if (!strncasecmp(language, "en", 2) && (strchr("-_", language[2]) || !strcasecmp(language, "english"))) language = "";
    pthread_mutex_lock(&lock);
    if (strncmp(spoken_now, language, sizeof spoken_now - 1)) {
        for (int i = 0; i < OWN_COUNT; i++) { free(said[i]); said[i] = NULL; }
        snprintf(spoken_now, sizeof spoken_now, "%s", language);
        if (spoken_now[0]) load();
    }
    int n = missing();
    pthread_mutex_unlock(&lock);
    return n;
}

int own_task(int most, struct buf *about, struct buf *ask, char language[20])
{
    static const char what[] =
        "A smart speaker says the sentences below by itself. Translate them for it into the language with the code ", how[] = ".\n"
        "They are heard, not read: short, plain and natural, as a friendly person there would say them, and polite the way devices are in that language. The speaker is a device and "
        "speaks of itself as I. \"My settings page\" is a page for the browser.\n"
        "Words in braces are places, filled in later with words as they are: {name} is the name of an AI, such as Claude; {timer} and {alarm} what it is for, such as pasta, eggs or "
        "work; {time} a time, such as 07:30; {reminder} and {request} what the user wanted to be told or done, in their words; {room} the name of a room, such as kitchen or office; "
        "{message} a whole sentence. Nobody knows the gender, number or case of what comes there: put no article or ending at a place that would be wrong for some, and no he, she, "
        "his or her for it. Keep each place as it is, in English and in braces, as often as it stands in the English sentence.\n"
        "RING_ENDS is the one that the speaker never says: people say these to it to end a ringing timer or alarm. Give what people there really say for that, at most twelve, "
        "each of one to four words, with commas between them.\n"
        "Answer only with one JSON object that has the same keys, each with its translation.";
    static int last; int n = 0, had = 0;    /* LAST: asked for before.  From there on: one that no AI translates well holds up no other */
    pthread_mutex_lock(&lock);
    snprintf(language, 20, "%s", spoken_now);
    puts_(about, what); puts_(about, language); puts_(about, how);
    for (int i = 1; i < OWN_COUNT; i++) if (said[i]) {     /* else each part of the list gets a tone of its own */
        puts_(about, had++ ? "," : " Translated already, so keep to the same tone, the same form of address and the same words for the same things: ["); put_json(about, said[i]);
    }
    if (had) puts_(about, "]");
    puts_(ask, "{");
    if (spoken_now[0]) for (int k = 1, from = last, i; k < OWN_COUNT && n < most; k++) if (!said[i = (from + k - 1) % (OWN_COUNT - 1) + 1]) { last = i; puts_(ask, n++ ? "," : ""); put_json(ask, list[i].key); puts_(ask, ":"); put_json(ask, list[i].english); }
    puts_(ask, "}");
    pthread_mutex_unlock(&lock);
    return n;
}
int own_take(const char *language, const char *answer)
{
    const char *from = strchr(answer, '{'), *to = strrchr(answer, '}'); struct json j = { 0 }; char t[OWN_MAX + 8]; int n = 0;      /* (some put it in a frame of ```) */
    if (!from || !to || to < from || json_parse(&j, from, (size_t)(to - from) + 1)) { json_free(&j); return 0; }
    pthread_mutex_lock(&lock);
    if (!strcmp(language, spoken_now))      /* (else the user picked another meanwhile) */
        for (int i = 1; i < OWN_COUNT; i++) { int k = json_get(&j, 0, list[i].key); if (!said[i] && json_type(&j, k) == J_STR && json_str(&j, k, t, sizeof t)) n += keep(i, t); }
    if (n) save();
    pthread_mutex_unlock(&lock);
    json_free(&j);
    return n;
}
void own_language(char out[20]) { pthread_mutex_lock(&lock); memcpy(out, spoken_now, sizeof spoken_now); pthread_mutex_unlock(&lock); }
void own_put(struct buf *b, int failed)
{
    pthread_mutex_lock(&lock);
    puts_(b, "{\"language\":"); put_json(b, spoken_now); puts_(b, !missing() ? ",\"state\":\"ready\"}" : failed ? ",\"state\":\"failed\"}" : ",\"state\":\"preparing\"}");
    pthread_mutex_unlock(&lock);
}
