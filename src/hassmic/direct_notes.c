#include "direct_notes.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "statefile.h"
#include "../third_party/monocypher.h"

/* state/direct-notes: a line for each, "<number> <text>", between them "*" for a noticed one, "-" for one that is forgotten and "@<unix time>" of its
 * last change.  state/direct-learn-off is there while it is not notes_learning.
 *
 * All paired Echos have the same ones (direct_peers.c).  A text is one note wherever it is, and of two states the later one counts; so a forgotten one
 * stays on the list, told to nobody but the other Echos, or one that was off meanwhile would bring it back */
#define MOST 40
#define NOTICED 20                          /* of them at most; the oldest makes room, also for what is asked for */
#define GONE 200                            /* forgotten ones, the last */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct note { int number, noticed, gone; long long at; char text[NOTE_TEXT + 1]; } notes[MOST + GONE + 1]; static int n, loaded;

static void in_state(char *out, size_t cap, const char *name) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", name); }
static void state_path(char *out, size_t cap) { in_state(out, cap, "direct-notes"); }
static void load(void)                      /* lock held, as below */
{
    char p[300], line[NOTE_TEXT + 50]; FILE *f; state_path(p, sizeof p);
    if (loaded || !(f = fopen(p, "r"))) { loaded = 1; return; }
    while (n < MOST + GONE && fgets(line, sizeof line, f)) {
        struct note x = { .at = 1 }; char *c; line[strcspn(line, "\n")] = 0; x.number = (int)strtol(line, &c, 10);
        if (c == line) continue;
        if (*c == '*') { x.noticed = 1; c++; }
        if (*c == '-') { x.gone = 1; c++; }
        if (*c == '@') x.at = strtoll(c + 1, &c, 10);
        if (*c != ' ' || !c[1]) continue;
        snprintf(x.text, sizeof x.text, "%s", c + 1); notes[n++] = x;
    }
    fclose(f); loaded = 1;
}
static int keep(void)
{
    char p[300]; struct buf b = { 0 }; int rc = -1; state_path(p, sizeof p);
    for (int i = 0; i < n; i++) { putf(&b, "%d%s%s@%lld ", notes[i].number, notes[i].noticed ? "*" : "", notes[i].gone ? "-" : "", notes[i].at); puts_(&b, notes[i].text); puts_(&b, "\n"); }
    if (!b.bad) rc = statefile_write(p, 0600, b.p ? b.p : "", b.n);
    buf_free(&b);
    return rc;
}
static void drop(int i) { memmove(&notes[i], &notes[i + 1], (size_t)(--n - i) * sizeof *notes); }
/* How many there are: forgotten ones, or known ones, of these all or only the NOTICED.  *OLDEST: the one that changed first */
static int count(int gone, int noticed, int *oldest)
{
    int c = 0; *oldest = -1;
    for (int i = 0; i < n; i++) if (notes[i].gone == gone && (!noticed || notes[i].noticed)) { c++; if (*oldest < 0 || notes[i].at < notes[*oldest].at) *oldest = i; }
    return c;
}
static void changed(struct note *x) { long long now = time(NULL); x->at = now > x->at ? now : x->at + 1; }
static void let_go(int i) { int old; notes[i].gone = 1; changed(&notes[i]); if (count(1, 0, &old) > GONE) drop(old); }
/* Room for one more, a NOTICED one or not.  0: there is none */
static int room_for(int noticed)
{
    int old, some, all = count(0, 0, &some), of = count(0, 1, &old);
    if (((noticed && of >= NOTICED) || all >= MOST) && old >= 0) { let_go(old); all--; }
    return all < MOST;
}
static int find(const char *text) { int i = 0; while (i < n && strcasecmp(notes[i].text, text)) i++; return i < n ? i : -1; }
/* X, known now: in the place of the forgotten one with its text, else at the end */
static struct note *known(struct note x)
{
    int i = find(x.text); x.number = 1; x.gone = 0;
    if (i >= 0) { if (x.at <= notes[i].at) x.at = notes[i].at + 1; drop(i); }
    for (int k = 0; k < n; k++) if (!notes[k].gone && notes[k].number >= x.number) x.number = notes[k].number + 1;
    notes[n] = x;
    return &notes[n++];
}
/* TEXT as it is kept.  NULL, or why it cannot be */
static const char *clean(const char *text, char t[NOTE_TEXT + 1])
{
    while (*text == ' ') text++;
    if (!*text) return "there is nothing to remember";
    if (strlen(text) > NOTE_TEXT) return "too long: at most 200 letters, so say it shorter or in two";
    strcpy(t, text); for (char *c = t; *c; c++) if ((unsigned char)*c < 0x20) *c = ' ';
    return NULL;
}
/* REPLACES: that noticed one makes room */
static const char *put_in(const char *text, int noticed, int replaces, int *number)
{
    struct note x = { .noticed = noticed, .at = time(NULL) }; const char *why = clean(text, x.text); int i, old = 0;
    if (why) return why;
    pthread_mutex_lock(&lock);
    load();
    if ((i = find(x.text)) >= 0 && !notes[i].gone) { *number = notes[i].number; if (notes[i].noticed && !noticed) { notes[i].noticed = 0; changed(&notes[i]); keep(); } goto out; }
    if (replaces) {
        while (old < n && (notes[old].gone || notes[old].number != replaces || !notes[old].noticed)) old++;
        if (old == n) { why = "there is no noticed one with that number; what the user asked for stays as it is"; goto out; }
        let_go(old);
    }
    if (!room_for(noticed)) why = "there is no room for more: something has to be forgotten first";
    else { *number = known(x)->number; if (keep()) { n--; why = "it could not be saved"; } }
out:
    pthread_mutex_unlock(&lock);
    return why;
}
const char *notes_add(const char *text, int *number) { return put_in(text, 0, 0, number); }
const char *notes_notice(const char *text, int replaces, int *number) { return put_in(text, 1, replaces, number); }
int notes_learning(int on)
{
    char p[300]; in_state(p, sizeof p, "direct-learn-off");
    if (!on) statefile_write(p, 0600, "", 0); else if (on > 0) unlink(p);
    return access(p, F_OK) != 0;
}
int notes_forget(int number)
{
    int went = 0, i = 0;
    pthread_mutex_lock(&lock);
    load();
    while (i < n) if (!notes[i].gone && (!number || notes[i].number == number)) { let_go(i); went++; i = 0; } else i++;     /* (letting go may drop another) */
    if (went) keep();
    pthread_mutex_unlock(&lock);
    return went;
}
void notes_tell(struct buf *b)
{
    pthread_mutex_lock(&lock);
    load();
    static const char *const heads[] = { "The user asked you to remember, each with its number:", "Noticed in earlier conversations with the people here, so it may be out of date; let it help, but do not bring it up:" };
    for (int k = 0; k < 2; k++) {
        int any = 0;
        for (int i = 0; i < n; i++) if (!notes[i].gone && notes[i].noticed == k) { if (!any++) puts_(b, heads[k]); putf(b, " (%d) ", notes[i].number); puts_(b, notes[i].text); }
        if (any) puts_(b, "\n\n");
    }
    pthread_mutex_unlock(&lock);
}
void notes_put(struct buf *b)
{
    int k = 0;
    pthread_mutex_lock(&lock);
    load(); puts_(b, "[");
    for (int i = 0; i < n; i++) if (!notes[i].gone) { putf(b, "%s{\"number\":%d,\"text\":", k++ ? "," : "", notes[i].number); put_json(b, notes[i].text); puts_(b, notes[i].noticed ? ",\"noticed\":true}" : ",\"noticed\":false}"); }
    puts_(b, "]");
    pthread_mutex_unlock(&lock);
}

/* ---------------------------------------------------------------- the same on all paired Echos */

void notes_sum(char out[NOTES_SUM])
{
    uint8_t all[8] = { 0 }, one[8]; char s[NOTE_TEXT + 40];
    pthread_mutex_lock(&lock);
    load();
    for (int i = 0; i < n; i++) {           /* (in whatever order they are) */
        int l = snprintf(s, sizeof s, "%d%d@%lld ", notes[i].noticed, notes[i].gone, notes[i].at) ; l += snprintf(s + l, sizeof s - (size_t)l, "%s", notes[i].text);
        crypto_blake2b(one, sizeof one, (const uint8_t *)s, (size_t)l); for (int k = 0; k < 8; k++) all[k] ^= one[k];
    }
    pthread_mutex_unlock(&lock);
    for (int k = 0; k < 8; k++) snprintf(out + 2 * k, 3, "%02x", all[k]);
}
int notes_give(struct buf *b, const struct json *j, int list, size_t most)
{
    int c = 0; char t[NOTE_TEXT + 1]; size_t from = b->n;
    pthread_mutex_lock(&lock);
    load(); puts_(b, "[");
    for (int i = 0; i < n && (!most || b->n - from < most); i++) {
        int has = 0;
        if (list >= 0) JSON_EACH(j, list, k) has |= json_int(j, json_get(j, k, "at"), 0) >= notes[i].at && !strcasecmp(json_str(j, json_get(j, k, "text"), t, sizeof t) ? t : "", notes[i].text);
        if (has) continue;
        puts_(b, c++ ? ",{\"text\":" : "{\"text\":"); put_json(b, notes[i].text); putf(b, ",\"at\":%lld,\"noticed\":%s,\"gone\":%s}", notes[i].at, notes[i].noticed ? "true" : "false", notes[i].gone ? "true" : "false");
    }
    puts_(b, "]");
    pthread_mutex_unlock(&lock);
    return c;
}
/* X counts, not Y; of the same moment each Echo picks the same */
static int later(const struct note *x, const struct note *y)
{
    return x->at != y->at ? x->at > y->at : x->gone != y->gone ? x->gone : x->noticed != y->noticed ? y->noticed : strcmp(x->text, y->text) > 0;
}
void notes_take(const struct json *j, int list)
{
    char t[NOTE_TEXT + 1]; int some = 0, old; long long now = time(NULL);
    pthread_mutex_lock(&lock);
    load();
    JSON_EACH(j, list, k) {
        struct note x = { .noticed = json_bool(j, json_get(j, k, "noticed"), 0), .gone = json_bool(j, json_get(j, k, "gone"), 0), .at = json_int(j, json_get(j, k, "at"), 1) };
        if (!json_str(j, json_get(j, k, "text"), t, sizeof t) || clean(t, x.text)) continue;
        if (x.at > now + 120) x.at = now + 120;         /* (its clock is wrong: not for ever the later one) */
        int i = find(x.text);
        if (i >= 0 && !later(&x, &notes[i])) continue;
        if (x.gone) { if (i >= 0) drop(i); notes[n++] = x; if (count(1, 0, &old) > GONE) drop(old); }
        else if (i >= 0 && !notes[i].gone) { x.number = notes[i].number; notes[i] = x; }
        else if (room_for(x.noticed)) known(x);
        else continue;
        some = 1;
    }
    if (some) keep();
    pthread_mutex_unlock(&lock);
}
