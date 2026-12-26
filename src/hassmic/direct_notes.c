#include "direct_notes.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "statefile.h"

/* state/direct-notes: a line for each, "<number> <text>" */
#define MOST 40
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct note { int number; char text[NOTE_TEXT + 1]; } notes[MOST]; static int n, loaded;

static void state_path(char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/direct-notes", d ? d : "/data/local/hassmic/state"); }
static void load(void)                      /* lock held, as below */
{
    char p[300], line[NOTE_TEXT + 20]; FILE *f; state_path(p, sizeof p);
    if (loaded || !(f = fopen(p, "r"))) { loaded = 1; return; }
    while (n < MOST && fgets(line, sizeof line, f)) { int at = 0; line[strcspn(line, "\n")] = 0; if (sscanf(line, "%d %n", &notes[n].number, &at) == 1 && at && line[at]) snprintf(notes[n++].text, sizeof notes->text, "%s", line + at); }
    fclose(f); loaded = 1;
}
static int keep(void)
{
    char p[300]; struct buf b = { 0 }; int rc = -1; state_path(p, sizeof p);
    for (int i = 0; i < n; i++) { putf(&b, "%d ", notes[i].number); puts_(&b, notes[i].text); puts_(&b, "\n"); }
    if (!b.bad) rc = statefile_write(p, 0600, b.p ? b.p : "", b.n);
    buf_free(&b);
    return rc;
}
const char *notes_add(const char *text, int *number)
{
    char t[NOTE_TEXT + 1]; const char *why = NULL; int next = 1, i = 0;
    while (*text == ' ') text++;
    if (!*text) return "there is nothing to remember";
    if (strlen(text) > NOTE_TEXT) return "too long: at most 200 letters, so say it shorter or in two";
    strcpy(t, text); for (char *c = t; *c; c++) if ((unsigned char)*c < 0x20) *c = ' ';
    pthread_mutex_lock(&lock);
    load();
    while (i < n && strcasecmp(notes[i].text, t)) { if (notes[i].number >= next) next = notes[i].number + 1; i++; }
    if (i < n) *number = notes[i].number;
    else if (n == MOST) why = "there is no room for more: something has to be forgotten first";
    else {
        notes[n].number = *number = next; strcpy(notes[n++].text, t);
        if (keep()) { n--; why = "it could not be saved"; }
    }
    pthread_mutex_unlock(&lock);
    return why;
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
    if (n) puts_(b, "The user asked you to remember, each with its number:");
    for (int i = 0; i < n; i++) { putf(b, " (%d) ", notes[i].number); puts_(b, notes[i].text); }
    if (n) puts_(b, "\n\n");
    pthread_mutex_unlock(&lock);
}
void notes_put(struct buf *b)
{
    pthread_mutex_lock(&lock);
    load(); puts_(b, "[");
    for (int i = 0; i < n; i++) { putf(b, "%s{\"number\":%d,\"text\":", i ? "," : "", notes[i].number); put_json(b, notes[i].text); puts_(b, "}"); }
    puts_(b, "]");
    pthread_mutex_unlock(&lock);
}
void notes_take(const struct json *j, int list)
{
    char t[NOTE_TEXT + 1]; int number;
    JSON_EACH(j, list, k) if (json_str(j, json_get(j, k, "text"), t, sizeof t)) notes_add(t, &number);
}
