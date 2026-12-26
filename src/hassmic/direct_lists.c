#include "direct_lists.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "direct_tools.h"
#include "plugin_store.h"

/* An entry's text is "<list>: <item>".  A list is there as long as something is on it */
#define MOST 200                            /* on all of them together */
#define NAME 60                             /* letters' bytes of a list's */
struct shared shared_lists = SHARED("direct-lists", "lists", "lists", 0, ENTRIES_GONE);       /* (all that is bought goes) */

static const char *item_of(const struct entry *e) { const char *c = strstr(e->text, ": "); return c ? c + 2 : e->text; }
static size_t name_of(const struct entry *e) { const char *c = strstr(e->text, ": "); return c ? (size_t)(c - e->text) : 0; }
static int on(const struct entry *e, const char *list) { size_t n = name_of(e); return !e->gone && strlen(list) == n && !strncasecmp(e->text, list, n); }
/* The entries that are there, those of LIST ("" all) in the order they were put on: the next one after *I, which begins at -1.  0: no more */
static int next(const char *list, int *i)
{
    const struct shared *s = &shared_lists; int best = -1;
    for (int k = 0; k < s->n; k++) {
        if (s->e[k].gone || (list[0] && !on(&s->e[k], list))) continue;
        if (*i >= 0 && (s->e[k].at < s->e[*i].at || (s->e[k].at == s->e[*i].at && k <= *i))) continue;
        if (best < 0 || s->e[k].at < s->e[best].at) best = k;
    }
    *i = best;
    return best >= 0;
}
static void items_put(struct buf *b, const char *list, int marks) { int i = -1, c = 0; puts_(b, "["); while (next(list, &i)) { if (c++) puts_(b, ","); put_json(b, marks ? shared_lists.e[i].mark : item_of(&shared_lists.e[i])); } puts_(b, "]"); }
/* The entry of LIST that ITEM means: the one that is called so, else the only one with a word that begins so ("milk" for "2 liters of milk"); -1 none, or several */
static int meant(const char *list, const char *item)
{
    const struct shared *s = &shared_lists; int i = -1, one = -1, c = 0;
    while (next(list, &i)) {
        const char *t = item_of(&s->e[i]), *p = t;
        if (!strcasecmp(t, item)) return i;
        while ((p = strcasestr(p, item)) && p > t && p[-1] != ' ') p++;
        if (p) { one = i; c++; }
    }
    return c == 1 ? one : -1;
}
/* EACH with the name of every list, by its first entry */
static void every(void (*each)(struct buf *b, const char *list, int count, int first), struct buf *b)
{
    const struct shared *s = &shared_lists; int i = -1, first = 1;
    while (next("", &i)) {
        char list[NAME + 1]; int k = -1, count = 0; snprintf(list, sizeof list, "%.*s", (int)name_of(&s->e[i]), s->e[i].text);
        next(list, &k); if (k != i) continue;
        k = -1; while (next(list, &k)) count++;
        each(b, list, count, first); first = 0;
    }
}
static void put_open(struct buf *b, const char *list, int first) { puts_(b, first ? "{\"list\":" : ",{\"list\":"); put_json(b, list); puts_(b, ",\"items\":"); items_put(b, list, 0); }
static void put_one(struct buf *b, const char *list, int count, int first) { (void)count; put_open(b, list, first); puts_(b, "}"); }
static void put_marked(struct buf *b, const char *list, int count, int first) { (void)count; put_open(b, list, first); puts_(b, ",\"marks\":"); items_put(b, list, 1); puts_(b, "}"); }
static void tell_one(struct buf *b, const char *list, int count, int first) { puts_(b, first ? "Lists there are now: " : ", "); puts_(b, list); putf(b, " (%d)", count); }
static void put_all(struct buf *b, void (*each)(struct buf *b, const char *list, int count, int first)) { shared_open(&shared_lists); puts_(b, "["); every(each, b); puts_(b, "]"); shared_close(&shared_lists); }
void lists_put(struct buf *b) { put_all(b, put_marked); }
void lists_tell(struct buf *b) { size_t n = b->n; shared_open(&shared_lists); every(tell_one, b); shared_close(&shared_lists); if (b->n > n) puts_(b, ".\n\n"); }

static void word(struct buf *b, int *c, const char *item) { puts_(b, (*c)++ ? "," : "["); put_json(b, item); }
static void words(struct buf *b, const char *name, struct buf *w, int c) { if (c) { puts_(b, ",\""); puts_(b, name); puts_(b, "\":"); puts_(b, w->p ? w->p : "["); puts_(b, "]"); b->bad |= w->bad; } buf_free(w); }
void lists_tool(const struct json *j, int a, struct buf *b)
{
    struct shared *s = &shared_lists; char what[12], list[ENTRY_TEXT + 1] = "", raw[ENTRY_TEXT + 8], text[2 * ENTRY_TEXT + 80]; int items = json_get(j, a, "items"), old, some = 0;
    json_str(j, json_get(j, a, "do"), what, sizeof what); json_str(j, json_get(j, a, "list"), raw, sizeof raw); shared_text(raw, list);
    for (char *c = list; *c; c++) if (*c == ':') *c = ' ';
    int add = !strcmp(what, "add"), remove = !strcmp(what, "remove"), clear = !strcmp(what, "clear");
    if (!add && !remove && !clear && strcmp(what, "read")) { puts_(b, "{\"error\":\"do is one of read, add, remove, clear\"}"); return; }
    if (!add && !remove && !clear && !list[0]) { puts_(b, "{\"lists\":"); put_all(b, put_one); puts_(b, "}"); return; }
    if (!list[0] || strlen(list) > NAME) { puts_(b, "{\"error\":\"which list? A short name is needed\"}"); return; }
    if ((add || remove) && json_type(j, items) != J_ARR) { puts_(b, "{\"error\":\"items is missing\"}"); return; }
    struct buf did = { 0 }, not = { 0 }, full = { 0 }; int ndid = 0, nnot = 0, nfull = 0;
    shared_open(s);
    if (clear) for (int i = -1; next(list, &i); i = -1) { word(&did, &ndid, item_of(&s->e[i])); shared_drop(s, i); some = 1; }
    if (add || remove) JSON_EACH(j, items, k) {
        text_of(j, k, raw, sizeof raw); ps_utf8_mend(raw); const char *item = raw + strspn(raw, " "); if (!*item) continue;      /* (a long one is cut, but still too long) */
        int l = snprintf(text, sizeof text, "%s: %s", list, item), i = remove ? meant(list, item) : shared_find(s, text), is = i >= 0 && !s->e[i].gone;
        if (remove && is) { word(&did, &ndid, item_of(&s->e[i])); shared_drop(s, i); some = 1; }
        else if (remove || is) word(&not, &nnot, item);
        else if (l > ENTRY_TEXT || shared_count(s, 0, 0, &old) >= MOST) word(&full, &nfull, item);
        else { shared_add(s, text, 0); word(&did, &ndid, item); some = 1; }
    }
    int bad = some && shared_keep(s);
    puts_(b, "{\"list\":"); put_json(b, list);
    words(b, add ? "added" : "removed", &did, ndid); words(b, add ? "on_it_already" : "not_on_it", &not, nnot); words(b, "no_room_for", &full, nfull);
    puts_(b, ",\"now_on_it\":"); items_put(b, list, 0); puts_(b, bad ? ",\"error\":\"it could not be saved\"}" : "}");
    shared_close(s);
}

static void take_off(const struct json *j, int marks, char *err, size_t cap)
{
    struct shared *s = &shared_lists; char m[ENTRY_TEXT + 1]; int went = 0;
    shared_open(s);
    JSON_EACH(j, marks, k) { json_str(j, k, m, sizeof m); int i = shared_find(s, m); if (i >= 0 && !s->e[i].gone) { shared_drop(s, i); went++; } }
    snprintf(err, cap, "%s", !went ? "it is off the list already" : shared_keep(s) ? "it could not be saved" : "");
    shared_close(s);
}
void lists_page(const char *args, char *err, size_t cap)
{
    struct json j = { 0 }, r = { 0 }; struct buf b = { 0 }; char item[44]; int n = 0; size_t l;
    snprintf(err, cap, "bad request");
    if (json_parse(&j, args, strlen(args)) || json_type(&j, 0) != J_OBJ) goto out;
    if (json_streq(&j, json_get(&j, 0, "do"), "remove")) { take_off(&j, json_get(&j, 0, "marks"), err, cap); goto out; }
    lists_tool(&j, 0, &b);
    if (b.bad || json_parse(&r, b.p, b.n) || json_str(&r, json_get(&r, 0, "error"), err, cap)) goto out;
    err[0] = 0; int full = json_get(&r, 0, "no_room_for");
    if (full < 0) goto out;
    snprintf(err, cap, "no room for");
    JSON_EACH(&r, full, k) if (n++ < 3) { json_str(&r, k, item, sizeof item); ps_utf8_mend(item); l = strlen(err); snprintf(err + l, cap - l, "%s \u201c%s%s\u201d", n > 1 ? "," : "", item, strlen(item) > 40 ? "\u2026" : ""); }
    l = strlen(err); if (n > 3) l += (size_t)snprintf(err + l, cap - l, " and %d more", n - 3);
    snprintf(err + l, cap - l, ". All lists together take %d things, each of %d letters at most with its list's name", MOST, ENTRY_TEXT);
out:
    json_free(&j); json_free(&r); buf_free(&b);
}
