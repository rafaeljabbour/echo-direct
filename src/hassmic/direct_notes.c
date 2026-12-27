#include "direct_notes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "statefile.h"

/* state/direct-learn-off is there while it is not notes_learning */
#define MOST 40                             /* here no more are added */
#define NOTICED 20                          /* of them at most; the oldest makes room, also for what is asked for */
struct shared shared_notes = SHARED("direct-notes", "notes", "remembers", NOTICED, 200);

/* Room for one more, a NOTICED one or not.  0: there is none */
static int room_for(int noticed)
{
    int old, some, all = shared_count(&shared_notes, 0, 0, &some), of = shared_count(&shared_notes, 0, 1, &old);
    if (((noticed && of >= NOTICED) || all >= MOST) && old >= 0) { shared_drop(&shared_notes, old); all--; }
    return all < MOST;
}
/* REPLACES: that noticed one makes room */
static const char *put_in(const char *text, int noticed, int replaces, int *number)
{
    char t[ENTRY_TEXT + 1]; const char *why = shared_text(text, t); int i, old = 0; struct entry *e = shared_notes.e;
    if (why) return why;
    shared_open(&shared_notes);
    if ((i = shared_find(&shared_notes, t)) >= 0 && !e[i].gone) { *number = e[i].number; if (e[i].noticed && !noticed) { e[i].noticed = 0; shared_changed(&e[i]); shared_keep(&shared_notes); } goto out; }
    if (replaces) {
        while (old < shared_notes.n && (e[old].gone || e[old].number != replaces || !e[old].noticed)) old++;
        if (old == shared_notes.n) { why = "there is no noticed one with that number; what the user asked for stays as it is"; goto out; }
        shared_drop(&shared_notes, old);
    }
    if (!room_for(noticed)) why = "there is no room for more: something has to be forgotten first";
    else { *number = shared_add(&shared_notes, t, noticed)->number; if (shared_keep(&shared_notes)) { shared_notes.n--; why = "it could not be saved"; } }
out:
    shared_close(&shared_notes);
    return why;
}
const char *notes_add(const char *text, int *number) { return put_in(text, 0, 0, number); }
const char *notes_notice(const char *text, int replaces, int *number) { return put_in(text, 1, replaces, number); }
int notes_learning(int on)
{
    char p[300]; const char *d = getenv("HASSMIC_STATE"); snprintf(p, sizeof p, "%s/direct-learn-off", d ? d : "/data/local/hassmic/state");
    if (!on) statefile_write(p, 0600, "", 0); else if (on > 0) unlink(p);
    return access(p, F_OK) != 0;
}
int notes_forget(int number)
{
    int went = 0, i = 0;
    shared_open(&shared_notes);
    while (i < shared_notes.n) if (!shared_notes.e[i].gone && (!number || shared_notes.e[i].number == number)) { shared_drop(&shared_notes, i); went++; i = 0; } else i++;
    if (went) shared_keep(&shared_notes);
    shared_close(&shared_notes);
    return went;
}
/* A telephone number as it is dialed, from S on: digits, a + before them, and none of what is written between.  Where it ends */
const char *notes_dialed(const char *s, char out[NOTE_NUMBER])
{
    size_t n = 0; const char *end = s;
    if (*s == '+') { out[n++] = *s++; end = s; }
    for (; *s && (strchr(" -./()", *s) || (*s >= '0' && *s <= '9')); s++) if (*s >= '0' && *s <= '9') { if (n < NOTE_NUMBER - 1) out[n++] = *s; end = s + 1; }
    out[n] = 0; return end;
}
int notes_number(const char *number)
{
    int found = 0; char one[NOTE_NUMBER];
    shared_open(&shared_notes);
    for (int i = 0; i < shared_notes.n && !found; i++) if (!shared_notes.e[i].gone && !shared_notes.e[i].noticed)
        for (const char *s = shared_notes.e[i].text; *s && !found; s++) if (*s == '+' || (*s >= '0' && *s <= '9')) { s = notes_dialed(s, one) - 1; found = !strcmp(one, number); }
    shared_close(&shared_notes);
    return found;
}
void notes_tell(struct buf *b)
{
    static const char *const heads[] = { "The user asked you to remember, each with its number:", "Noticed in earlier conversations with the people here, so it may be out of date; let it help, but do not bring it up:" };
    shared_open(&shared_notes);
    for (int k = 0; k < 2; k++) {
        int any = 0;
        for (int i = 0; i < shared_notes.n; i++) if (!shared_notes.e[i].gone && shared_notes.e[i].noticed == k) { if (!any++) puts_(b, heads[k]); putf(b, " (%d) ", shared_notes.e[i].number); puts_(b, shared_notes.e[i].text); }
        if (any) puts_(b, "\n\n");
    }
    shared_close(&shared_notes);
}
void notes_put(struct buf *b)
{
    int k = 0;
    shared_open(&shared_notes); puts_(b, "[");
    for (int i = 0; i < shared_notes.n; i++) if (!shared_notes.e[i].gone) { putf(b, "%s{\"number\":%d,\"text\":", k++ ? "," : "", shared_notes.e[i].number); put_json(b, shared_notes.e[i].text); puts_(b, shared_notes.e[i].noticed ? ",\"noticed\":true}" : ",\"noticed\":false}"); }
    puts_(b, "]");
    shared_close(&shared_notes);
}
