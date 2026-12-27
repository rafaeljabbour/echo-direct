#include "direct_lists.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "direct_buf.h"
#include "direct_own.h"
#include "direct_talk.h"
#include "plugin_store.h"
#include "screen.h"

/* An entry's text is "<list>: <item>".  A list is there as long as something is on it.  An entry's `noticed` is its mark that an AI put it on after it read text
 * from outside (direct_talk.h): one that somebody says anew or types on the page loses it */
#define MOST 200                            /* on all of them together */
#define NAME 60                             /* letters' bytes of a list's */
struct shared shared_lists = SHARED("direct-lists", "lists", "lists", 0, ENTRIES_GONE);       /* (all that is bought goes) */

static const char *item_of(const struct entry *e) { const char *c = strstr(e->text, ": "); return c ? c + 2 : e->text; }
static size_t name_of(const struct entry *e) { const char *c = strstr(e->text, ": "); return c ? (size_t)(c - e->text) : 0; }
static const char *told(struct tool_call *c, const struct entry *e) { c->outside |= e->noticed; return item_of(e); }       /* for an AI */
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
static void items_put(struct tool_call *c, const char *list, int marks) { struct buf *const b = c->b; int i = -1, k = 0; puts_(b, "["); while (next(list, &i)) { if (k++) puts_(b, ","); put_json(b, marks ? shared_lists.e[i].mark : told(c, &shared_lists.e[i])); } puts_(b, "]"); }
static void word(struct buf *b, int *c, const char *item) { puts_(b, (*c)++ ? "," : "["); put_json(b, item); }
static int begins(const char *t, const char *item) { const char *p = t; while ((p = strcasestr(p, item)) && p > t && p[-1] != ' ') p++; return p != NULL; }      /* a word of T does so */
/* The entry of LIST that ITEM means: the one that is called so, else the only one with a word that begins so ("milk" for "2 liters of milk"); -1 none, or several:
 * then FIT has those, as JSON's strings, which C's AI is told */
static int meant(struct tool_call *c, const char *list, const char *item, struct buf *fit)
{
    const struct shared *s = &shared_lists; int i = -1, one = -1, n = 0;
    while (next(list, &i)) {
        if (!strcasecmp(item_of(&s->e[i]), item)) return i;
        if (begins(item_of(&s->e[i]), item)) { one = i; n++; }
    }
    if (n < 2) return one;
    i = -1; n = 0; while (next(list, &i)) if (begins(item_of(&s->e[i]), item)) word(fit, &n, told(c, &s->e[i]));
    return -1;
}
/* EACH with the name of every list, by its first entry.  COUNT: what is on it; OWN: how much of that without the mark */
typedef void each_fn(struct tool_call *c, const char *list, int count, int own, int first);
static void every(each_fn *each, struct tool_call *c)
{
    const struct shared *s = &shared_lists; int i = -1, first = 1;
    while (next("", &i)) {
        char list[NAME + 1]; int k = -1, count = 0, own = 0; snprintf(list, sizeof list, "%.*s", (int)name_of(&s->e[i]), s->e[i].text);
        next(list, &k); if (k != i) continue;
        k = -1; while (next(list, &k)) { count++; own += !s->e[k].noticed; }
        each(c, list, count, own, first); first = 0;
    }
}
static void put_open(struct tool_call *c, const char *list, int first) { struct buf *const b = c->b; puts_(b, first ? "{\"list\":" : ",{\"list\":"); put_json(b, list); puts_(b, ",\"items\":"); items_put(c, list, 0); }
static void put_one(struct tool_call *c, const char *list, int count, int own, int first) { (void)count; (void)own; put_open(c, list, first); puts_(c->b, "}"); }
static void put_marked(struct tool_call *c, const char *list, int count, int own, int first) { (void)count; (void)own; put_open(c, list, first); puts_(c->b, ",\"marks\":"); items_put(c, list, 1); puts_(c->b, "}"); }
/* Every question begins with these, and has read nothing then: so not the name of a list that has only what an AI put on it after text from outside.  That name is such
 * text itself.  The tool tells it, and counts as having read it */
static int unnamed;
static void tell_one(struct tool_call *c, const char *list, int count, int own, int first) { (void)first; if (!own) { unnamed++; return; } puts_(c->b, ", "); puts_(c->b, list); putf(c->b, " (%d)", count); }
static void name_one(struct tool_call *c, const char *list, int count, int own, int first) { (void)count; (void)first; if (!own) return; if (c->b->n > 1) puts_(c->b, ","); put_json(c->b, list); }
int lists_names(struct buf *b) { shared_open(&shared_lists); every(name_one, &(struct tool_call){ .b = b }); shared_close(&shared_lists); return b->n > 1; }
static void put_all(struct tool_call *c, each_fn *each) { shared_open(&shared_lists); puts_(c->b, "["); every(each, c); puts_(c->b, "]"); shared_close(&shared_lists); }
void lists_put(struct buf *b) { put_all(&(struct tool_call){ .b = b }, put_marked); }
void lists_tell(struct buf *b)
{
    struct buf named = { 0 };
    shared_open(&shared_lists); unnamed = 0; every(tell_one, &(struct tool_call){ .b = &named }); const int more = unnamed; shared_close(&shared_lists);
    if (named.n) { puts_(b, "Lists there are now: "); puts_(b, named.p + 2); }
    if (more) putf(b, named.n ? ", and %d more that the tool lists names" : "Lists there are now: %d, which the tool lists names", more);
    if (named.n || more) puts_(b, ".\n\n");
    b->bad |= named.bad; buf_free(&named);
}

/* A list for a screen (screen_card): what was just put on or taken off, then the rest */
static void card_row(struct screen_card *c, const char *left, int state)
{
    if (c->n == SCREEN_ROWS) { c->more++; return; }
    snprintf(c->row[c->n].left, sizeof c->row[0].left, "%s", left); c->row[c->n].day = NO_DAY; c->row[c->n++].state = state;
}
static void card_show(struct screen_card *c)
{
    char nothing[96]; if (!c->n) card_row(c, own_say(nothing, sizeof nothing, OWN_CARD_NOTHING, NULL, NULL), ROW_PLAIN);
    screen_card(c);
}
static int fresh(const struct screen_card *c, int n, const char *item) { while (n-- > 0) if (!strncmp(c->row[n].left, item, sizeof c->row[n].left - 1)) return 1; return 0; }
static void card_all(struct screen_card *c)        /* all of them: which list a thing is on stands beside it */
{
    shared_open(&shared_lists);
    for (int i = -1; next("", &i); ) {
        const int n = c->n; card_row(c, item_of(&shared_lists.e[i]), ROW_PLAIN);
        if (c->n > n) snprintf(c->row[n].right, sizeof c->row[n].right, "%.*s", (int)name_of(&shared_lists.e[i]), shared_lists.e[i].text);
    }
    shared_close(&shared_lists); card_show(c);
}

static void words(struct buf *b, const char *name, struct buf *w, int c) { if (c) { puts_(b, ",\""); puts_(b, name); puts_(b, "\":"); puts_(b, w->p ? w->p : "["); puts_(b, "]"); b->bad |= w->bad; } buf_free(w); }
void lists_tool(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; struct screen_card card = { .day = NO_DAY, .stays = 30 };
    struct shared *s = &shared_lists; char what[12], list[ENTRY_TEXT + 1] = "", raw[ENTRY_TEXT + 8], text[2 * ENTRY_TEXT + 80]; int items = json_get(j, a, "items"), old, some = 0;
    json_str(j, json_get(j, a, "do"), what, sizeof what); json_str(j, json_get(j, a, "list"), raw, sizeof raw); shared_text(raw, list);
    for (char *c = list; *c; c++) if (*c == ':') *c = ' ';
    int add = !strcmp(what, "add"), remove = !strcmp(what, "remove"), clear = !strcmp(what, "clear");
    if (!add && !remove && !clear && strcmp(what, "read")) { puts_(b, "{\"error\":\"do is one of read, add, remove, clear\"}"); return; }
    if (!add && !remove && !clear && !list[0]) { puts_(b, "{\"lists\":"); put_all(c, put_one); puts_(b, "}"); card_all(&card); return; }
    if (!list[0] || strlen(list) > NAME) { puts_(b, "{\"error\":\"which list? A short name is needed\"}"); return; }
    if ((add || remove) && json_type(j, items) != J_ARR) { puts_(b, "{\"error\":\"items is missing\"}"); return; }
    struct buf did = { 0 }, not = { 0 }, full = { 0 }, several = { 0 }; int ndid = 0, nnot = 0, nfull = 0;
    shared_open(s);
    if (clear) for (int i = -1; next(list, &i); i = -1) { word(&did, &ndid, told(c, &s->e[i])); card_row(&card, item_of(&s->e[i]), ROW_DONE); shared_drop(s, i); some = 1; }
    if (add || remove) JSON_EACH(j, items, k) {
        text_of(j, k, raw, sizeof raw); ps_utf8_mend(raw); const char *item = raw + strspn(raw, " "); if (!*item) continue;      /* (a long one is cut, but still too long) */
        struct buf fit = { 0 }; int l = snprintf(text, sizeof text, "%s: %s", list, item), i = remove ? meant(c, list, item, &fit) : shared_find(s, text), is = i >= 0 && !s->e[i].gone;
        if (remove && is) { word(&did, &ndid, told(c, &s->e[i])); card_row(&card, item_of(&s->e[i]), ROW_DONE); shared_drop(s, i); some = 1; }
        else if (fit.n) { puts_(&several, several.n ? "," : ",\"several_fit\":{"); put_json(&several, item); puts_(&several, ":"); puts_(&several, fit.p); puts_(&several, "]"); several.bad |= fit.bad; }
        else if (remove || is) { word(&not, &nnot, item); if (is && s->e[i].noticed && !c->after) { s->e[i].noticed = 0; shared_changed(&s->e[i]); some = 1; } }     /* (said anew) */
        else if (l > ENTRY_TEXT || shared_count(s, 0, 0, &old) >= MOST) word(&full, &nfull, item);
        else { shared_add(s, text, c->after); word(&did, &ndid, item); card_row(&card, item, ROW_NOW); some = 1; }
        buf_free(&fit);
    }
    int bad = some && shared_keep(s);
    puts_(b, "{\"list\":"); put_json(b, list);
    words(b, add ? "added" : "removed", &did, ndid); words(b, add ? "on_it_already" : "not_on_it", &not, nnot); words(b, "no_room_for", &full, nfull);
    const int unsure = several.n != 0; if (unsure) { puts_(b, several.p); puts_(b, "}"); } b->bad |= several.bad; buf_free(&several);
    puts_(b, ",\"now_on_it\":"); items_put(c, list, 0); puts_(b, bad ? ",\"error\":\"it could not be saved\"}" : "}");
    c->as_asked = ndid && !nnot && !nfull && !unsure && !bad;
    const int news = card.n; snprintf(card.title, sizeof card.title, "%s", list); if (card.title[0] >= 'a' && card.title[0] <= 'z') card.title[0] -= 32;
    int all = 0;
    for (int i = -1; next(list, &i); all++) if (!add || !fresh(&card, news, item_of(&s->e[i]))) card_row(&card, item_of(&s->e[i]), ROW_PLAIN);
    if (add) card.more = all - card.n;      /* (of many new ones only those with a row are known by it) */
    shared_close(s);
    card_show(&card);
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
    lists_tool(&(struct tool_call){ .j = &j, .b = &b });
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
