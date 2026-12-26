#include "direct_notes.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "statefile.h"

/* state/direct-notes: a line for each, "<number> <text>", with "<number>* " a noticed one.  state/direct-learn-off is there while it is not notes_learning */
#define MOST 40
#define NOTICED 20                          /* of them at most; the oldest makes room, also for what is asked for */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct note { int number, noticed; char text[NOTE_TEXT + 1]; } notes[MOST]; static int n, loaded;

static void in_state(char *out, size_t cap, const char *name) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", name); }
static void state_path(char *out, size_t cap) { in_state(out, cap, "direct-notes"); }
static void load(void)                      /* lock held, as below */
{
    char p[300], line[NOTE_TEXT + 20]; FILE *f; state_path(p, sizeof p);
    if (loaded || !(f = fopen(p, "r"))) { loaded = 1; return; }
    while (n < MOST && fgets(line, sizeof line, f)) {
        char *at; line[strcspn(line, "\n")] = 0; notes[n].number = (int)strtol(line, &at, 10);
        if (at == line || !(notes[n].noticed = *at == '*', at += *at == '*', *at == ' ') || !at[1]) continue;
        snprintf(notes[n++].text, sizeof notes->text, "%s", at + 1);
    }
    fclose(f); loaded = 1;
}
static int keep(void)
{
    char p[300]; struct buf b = { 0 }; int rc = -1; state_path(p, sizeof p);
    for (int i = 0; i < n; i++) { putf(&b, notes[i].noticed ? "%d* " : "%d ", notes[i].number); puts_(&b, notes[i].text); puts_(&b, "\n"); }
    if (!b.bad) rc = statefile_write(p, 0600, b.p ? b.p : "", b.n);
    buf_free(&b);
    return rc;
}
static int drop_noticed(void)               /* the oldest.  1: there was one */
{
    for (int i = 0; i < n; i++) if (notes[i].noticed) { memmove(&notes[i], &notes[i + 1], (size_t)(--n - i) * sizeof *notes); return 1; }
    return 0;
}
/* REPLACES: that noticed one makes room */
static const char *put_in(const char *text, int noticed, int replaces, int *number)
{
    char t[NOTE_TEXT + 1]; const char *why = NULL; int next = 1, i = 0, of = 0;
    while (*text == ' ') text++;
    if (!*text) return "there is nothing to remember";
    if (strlen(text) > NOTE_TEXT) return "too long: at most 200 letters, so say it shorter or in two";
    strcpy(t, text); for (char *c = t; *c; c++) if ((unsigned char)*c < 0x20) *c = ' ';
    pthread_mutex_lock(&lock);
    load();
    while (i < n && strcasecmp(notes[i].text, t)) { if (notes[i].number >= next) next = notes[i].number + 1; of += notes[i++].noticed; }
    if (i < n) { *number = notes[i].number; if (notes[i].noticed && !noticed) { notes[i].noticed = 0; keep(); } goto out; }
    if (replaces) {
        for (i = 0; i < n && (notes[i].number != replaces || !notes[i].noticed); i++) ;
        if (i == n) { why = "there is no noticed one with that number; what the user asked for stays as it is"; goto out; }
        memmove(&notes[i], &notes[i + 1], (size_t)(--n - i) * sizeof *notes); of--;
    }
    if ((noticed && of >= NOTICED) || n == MOST) drop_noticed();
    if (n == MOST) why = "there is no room for more: something has to be forgotten first";
    else {
        notes[n].number = *number = next; notes[n].noticed = noticed; strcpy(notes[n++].text, t);
        if (keep()) { n--; why = "it could not be saved"; }
    }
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
    int gone = 0;
    pthread_mutex_lock(&lock);
    load();
    for (int i = 0; i < n; ) if (!number || notes[i].number == number) { memmove(&notes[i], &notes[i + 1], (size_t)(--n - i) * sizeof *notes); gone++; } else i++;
    if (gone) keep();
    pthread_mutex_unlock(&lock);
    return gone;
}
void notes_tell(struct buf *b)
{
    pthread_mutex_lock(&lock);
    load();
    static const char *const heads[] = { "The user asked you to remember, each with its number:", "Noticed in earlier conversations with the people here, so it may be out of date; let it help, but do not bring it up:" };
    for (int k = 0; k < 2; k++) {
        int any = 0;
        for (int i = 0; i < n; i++) if (notes[i].noticed == k) { if (!any++) puts_(b, heads[k]); putf(b, " (%d) ", notes[i].number); puts_(b, notes[i].text); }
        if (any) puts_(b, "\n\n");
    }
    pthread_mutex_unlock(&lock);
}
void notes_put(struct buf *b)
{
    pthread_mutex_lock(&lock);
    load(); puts_(b, "[");
    for (int i = 0; i < n; i++) { putf(b, "%s{\"number\":%d,\"text\":", i ? "," : "", notes[i].number); put_json(b, notes[i].text); puts_(b, notes[i].noticed ? ",\"noticed\":true}" : ",\"noticed\":false}"); }
    puts_(b, "]");
    pthread_mutex_unlock(&lock);
}
void notes_take(const struct json *j, int list)
{
    char t[NOTE_TEXT + 1]; int number;
    JSON_EACH(j, list, k) if (json_str(j, json_get(j, k, "text"), t, sizeof t)) put_in(t, json_bool(j, json_get(j, k, "noticed"), 0), 0, &number);
}
