#include "direct_calendar.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "clock.h"
#include "direct_own.h"
#include "direct_wire.h"
#include "http.h"
#include "ical.h"
#include "screen.h"
#include "statefile.h"
#include "../third_party/monocypher.h"

/* state/direct-calendars: a line for each, "<title>\t<address>" */
#define MOST 8
#define TITLE 60
#define URL 1000
#define FRESH_S 600                         /* one read longer ago is read again when it is asked for */
#define READ_S 12
#define YEAR (366 * 86400LL)                /* what is kept: so much before and after now */
#define TOLD 40                             /* events in one answer */
struct calendar { char title[TITLE + 1], url[URL], said[160]; struct ical *has; long long read_at; time_t about; };
/* WORK is held while a calendar is read or searched, and for every change of the list; LOCK, a leaf, by those who only look at the list too */
static pthread_mutex_t work = PTHREAD_MUTEX_INITIALIZER, lock = PTHREAD_MUTEX_INITIALIZER;
static struct calendar *cal[MOST]; static int n, loaded;

static void state_path(char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/direct-calendars", d ? d : "/data/local/hassmic/state"); }
static void load(void)                      /* lock held */
{
    char p[300], line[TITLE + URL + 4], *url; FILE *f; state_path(p, sizeof p);
    if (loaded++ || !(f = fopen(p, "r"))) { loaded = 1; return; }
    while (n < MOST && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        if (!(url = strchr(line, '\t')) || !(cal[n] = calloc(1, sizeof *cal[n]))) continue;
        *url++ = 0; snprintf(cal[n]->title, sizeof cal[n]->title, "%s", line); snprintf(cal[n++]->url, URL, "%s", url);
    }
    fclose(f); crypto_wipe(line, sizeof line);
}
static int keep(void)
{
    char p[300]; struct buf b = { 0 }; int rc = -1; state_path(p, sizeof p);
    for (int i = 0; i < n; i++) { puts_(&b, cal[i]->title); puts_(&b, "\t"); puts_(&b, cal[i]->url); puts_(&b, "\n"); }
    if (!b.bad) rc = statefile_write(p, 0600, b.p ? b.p : "", b.n);
    if (b.p) crypto_wipe(b.p, b.n);
    buf_free(&b);
    return rc;
}
static void done_with(struct calendar *c) { if (c) { ical_free(c->has); crypto_wipe(c, sizeof *c); free(c); } }
static int titled(const char *title) { int i = 0; while (i < n && strcasecmp(cal[i]->title, title)) i++; return i; }

static int piece(void *arg, const void *d, size_t len) { return ical_feed(arg, d, len); }
static int only_good(void *arg, int status, long long len) { (void)arg; (void)len; return status < 200 || status > 299; }
/* C read again (work held): 0, or -1 and why in WHY, and what was read before stays */
static int fetch(struct calendar *c, const struct limit *l, char *why, size_t cap)
{
    char err[200] = ""; time_t now = time(NULL); struct ical *new = ical_new(now - YEAR, now + YEAR); long long end = limit_end(l, READ_S * 1000);
    struct http r = { .url = c->url, .agent = "hassmic", .redirects = 5, .redirect_https = !strncmp(c->url, "https:", 6), .verify = 1, .away = 2, .connect_s = limit_s(end), .total_s = limit_s(end),
                      .stop = l ? l->stop : NULL, .head = only_good, .data = piece, .arg = new };
    int rc = new ? http_run(&r, err, sizeof err) : HTTP_FAILED, good = r.status >= 200 && r.status <= 299; why[0] = 0;
    if (rc == HTTP_CANCELLED) snprintf(why, cap, "the user interrupted");
    else if (r.status && !good) snprintf(why, cap, r.status == 404 || r.status == 403 || r.status == 401 || r.status == 410 ? "its address is not valid, or no longer (%d): copy it from the calendar again" : "it answered with an error (%d)", r.status);
    else if (rc == HTTP_ENDED || (rc == HTTP_OK && ical_done(new) < 0)) snprintf(why, cap, "what is at this address is not a calendar, or more than fits");
    else if (rc) snprintf(why, cap, http_cert_refused(err) ? "it shows a certificate that the Echo cannot check" : http_too_slow(err) ? "it took too long" : "it cannot be reached");
    if (why[0]) { ical_free(new); fprintf(stderr, "direct: a calendar was not read: %s\n", why); return -1; }
    ical_free(c->has); c->has = new; c->read_at = limit_now(); c->about = now;
    return 0;
}

/* ... and what the settings page says of it */
static int read_again(struct calendar *c, const struct limit *l, char *why, size_t cap)
{
    int bad = fetch(c, l, why, cap);
    pthread_mutex_lock(&lock); snprintf(c->said, sizeof c->said, "%s", bad && !limit_stopped(l) ? why : ""); pthread_mutex_unlock(&lock);
    return bad;
}

/* The address as the Echo uses it: 0, -1 and why */
static int address(const char *text, char url[URL], char *why, size_t cap)
{
    while (*text == ' ') text++;
    int len = snprintf(url, URL, "%s%s", !strncasecmp(text, "webcal://", 9) ? "https://" : "", text + (!strncasecmp(text, "webcal://", 9) ? 9 : 0));
    while (len > 0 && len < URL && url[len - 1] == ' ') url[--len] = 0;
    for (const char *p = url; *p; p++) if ((unsigned char)*p <= ' ' || (unsigned char)*p > '~') len = URL;
    if (len >= URL || (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) || strcspn(url + 8, "@") < strcspn(url + 8, "/")) { snprintf(why, cap, "that is not an address: it starts with https://"); return -1; }
    if (url[4] == ':' && !direct_home_url(url)) { snprintf(why, cap, "outside your home the address must start with https://, or others could read the calendar too"); return -1; }
    return 0;
}
/* TITLE at URL, READ: only if it can be; REPLACE: the one of that title gets the address */
static int add(const char *title, const char *url, int read, int replace, char *why, size_t cap)
{
    struct calendar *c = calloc(1, sizeof *c), *was; int i, rc = -1; if (!c) { snprintf(why, cap, "no memory"); return -1; }
    while (*title == ' ') title++;
    snprintf(c->title, sizeof c->title, "%s", title); for (char *p = c->title; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
    pthread_mutex_lock(&work);
    pthread_mutex_lock(&lock); load(); pthread_mutex_unlock(&lock);
    i = titled(c->title); was = i < n ? cal[i] : NULL;
    if (!c->title[0] || strlen(title) > TITLE) snprintf(why, cap, "it needs a title of at most %d letters", TITLE);
    else if (was && !replace) snprintf(why, cap, "there is a calendar with this title already");
    else if (i == MOST) snprintf(why, cap, "at most %d calendars", MOST);
    else if (!address(url, c->url, why, cap) && !(read && fetch(c, NULL, why, cap))) {
        pthread_mutex_lock(&lock);
        cal[i] = c; n += !was; rc = keep();
        if (rc) { cal[i] = was; n -= !was; snprintf(why, cap, "it could not be saved"); } else c = was;
        pthread_mutex_unlock(&lock);
    }
    done_with(c);
    pthread_mutex_unlock(&work);
    return rc;
}

int calendars(void) { pthread_mutex_lock(&lock); load(); int all = n; pthread_mutex_unlock(&lock); return all; }
int calendar_add(const char *json, char *why, size_t cap)
{
    struct json j = { 0 }; char title[TITLE * 2], url[URL + 20]; int rc = -1;
    if (json_parse(&j, json, strlen(json)) || !json_str(&j, json_get(&j, 0, "title"), title, sizeof title) || !json_str(&j, json_get(&j, 0, "url"), url, sizeof url)) snprintf(why, cap, "not understood");
    else rc = add(title, url, 1, 0, why, cap);
    json_free(&j); crypto_wipe(url, sizeof url);
    return rc;
}
int calendar_remove(const char *title)
{
    pthread_mutex_lock(&work); pthread_mutex_lock(&lock);
    load(); int i = titled(title), there = i < n;
    if (there) { done_with(cal[i]); memmove(cal + i, cal + i + 1, (size_t)(--n - i) * sizeof *cal); keep(); }
    pthread_mutex_unlock(&lock); pthread_mutex_unlock(&work);
    return there ? 0 : -1;
}
int calendar_try(int i)
{
    char why[200]; pthread_mutex_lock(&work);
    pthread_mutex_lock(&lock); load(); pthread_mutex_unlock(&lock);
    int there = i >= 0 && i < n; if (there) read_again(cal[i], NULL, why, sizeof why);
    pthread_mutex_unlock(&work);
    return there ? 0 : -1;
}
void calendars_put(struct buf *b)
{
    char host[300];
    pthread_mutex_lock(&lock); load(); puts_(b, "[");
    for (int i = 0; i < n; i++) {
        const char *h = strstr(cal[i]->url, "://"); h = h ? h + 3 : cal[i]->url; snprintf(host, sizeof host, "%.*s", (int)strcspn(h, ":/?#"), h);
        puts_(b, i ? ",{\"title\":" : "{\"title\":"); put_json(b, cal[i]->title); puts_(b, ",\"host\":"); put_json(b, host);
        snprintf(host, sizeof host, "%.*s", (int)(h - cal[i]->url + strcspn(h, "/?#")), cal[i]->url); puts_(b, ",\"goes_to\":"); put_json(b, host); puts_(b, ",\"said\":"); put_json(b, cal[i]->said); puts_(b, "}");
    }
    puts_(b, "]"); pthread_mutex_unlock(&lock);
}
void calendars_give(struct buf *b)
{
    pthread_mutex_lock(&lock); load(); puts_(b, "[");
    for (int i = 0; i < n; i++) { puts_(b, i ? ",{\"title\":" : "{\"title\":"); put_json(b, cal[i]->title); puts_(b, ",\"url\":"); put_json(b, cal[i]->url); puts_(b, "}"); }
    puts_(b, "]"); pthread_mutex_unlock(&lock);
}
void calendars_take(const struct json *j, int list)
{
    char title[TITLE * 2], url[URL + 20], why[200];
    JSON_EACH(j, list, k) if (json_str(j, json_get(j, k, "title"), title, sizeof title) && json_str(j, json_get(j, k, "url"), url, sizeof url)) add(title, url, 0, 1, why, sizeof why);
    crypto_wipe(url, sizeof url);
}

/* ---------------------------------------------------------------- the tool */

struct found { struct ical_event e; int from; };
struct finds { struct found *f; int n, from, bad; };
static int found(void *arg, const struct ical_event *e)
{
    struct finds *s = arg;
    if (s->n % 64 == 0) { struct found *f = s->n < 6400 ? realloc(s->f, (size_t)(s->n + 64) * sizeof *f) : NULL; if (!f) return -1; s->f = f; }
    s->f[s->n++] = (struct found){ *e, s->from };
    return 0;
}
static int sooner(const void *a, const void *b) { const struct ical_event *x = a, *y = b; return x->start != y->start ? (x->start > y->start) - (x->start < y->start) : y->all_day - x->all_day; }
/* The Echo's time_t ends in 2038: what goes on for longer is told as until then */
static time_t stamp(long long t) { time_t at = (time_t)t; return at == t ? at : t < 0 ? INT32_MIN : INT32_MAX; }
static void when(struct buf *b, const char *key, long long t, const char *form)
{
    char s[60]; struct tm tm; local_time(stamp(t), &tm); strftime(s, sizeof s, form, &tm);
    puts_(b, ",\""); puts_(b, key); puts_(b, "\":"); put_json(b, s);
}
/* The same for a screen (screen_card): of several DAYS each line says its day */
static void card(const struct finds *s, long days, const char *search, time_t first)
{
    struct screen_card c = { .day = NO_DAY, .stays = 20, .more = s->n > SCREEN_ROWS ? s->n - SCREEN_ROWS : 0 }; struct tm tm; const time_t now = time(NULL); int on = 0;
    local_time(first, &tm);
    if (search[0]) snprintf(c.title, sizeof c.title, "%s", search); else if (days == 1) c.day = tm.tm_wday; else own_say(c.title, sizeof c.title, OWN_CARD_CALENDAR, NULL, NULL);
    for (; c.n < s->n && c.n < SCREEN_ROWS; c.n++) {
        const struct ical_event *e = &s->f[c.n].e; struct screen_row *r = &c.row[c.n]; local_time(stamp(e->start > first ? e->start : first), &tm);
        snprintf(r->left, sizeof r->left, "%s", e->what[0] ? e->what : "?"); if (!e->all_day) { local_time(stamp(e->start), &tm); strftime(r->right, sizeof r->right, "%H:%M", &tm); }
        r->day = days == 1 ? NO_DAY : tm.tm_wday;
        if (!e->all_day && !on && e->end > now && e->start <= now) { r->state = ROW_NOW; on = 1; }      /* it is on now */
    }
    if (search[0]) for (int i = 0; i < c.n; i++) if (s->f[i].e.start > now + 6 * 86400LL) {        /* a weekday does not say which week: the date does */
        local_time(stamp(s->f[i].e.start), &tm); strftime(c.row[i].right, sizeof c.row[i].right, "%Y-%m-%d", &tm);
    }
    if (!c.n) { own_say(c.row[0].left, sizeof c.row[0].left, OWN_CARD_NOTHING, NULL, NULL); c.row[0].day = NO_DAY; c.n = 1; }
    screen_card(&c);
}
void calendar_tool(const struct json *j, int a, const struct limit *l, struct buf *b)
{
    char from[20], search[80], why[200]; struct tm tm; time_t now = time(NULL), first, last; struct finds s = { 0 }; int read = 0, told;
    int y, m, d; json_str(j, json_get(j, a, "from"), from, sizeof from); json_str(j, json_get(j, a, "search"), search, sizeof search);
    long days = search[0] ? 366 : (long)json_int(j, json_get(j, a, "days"), 1); days = days < 1 ? 1 : days > 366 ? 366 : days;
    local_time(now, &tm);
    if (sscanf(from, "%4d-%2d-%2d", &y, &m, &d) == 3) { tm.tm_year = y - 1900; tm.tm_mon = m - 1; tm.tm_mday = d; }
    else if (from[0]) { puts_(b, "{\"error\":\"from is a date, YYYY-MM-DD\"}"); return; }
    tm.tm_hour = tm.tm_min = tm.tm_sec = 0; tm.tm_isdst = -1; first = mktime(&tm);
    tm.tm_mday += (int)days; tm.tm_hour = tm.tm_min = tm.tm_sec = 0; tm.tm_isdst = -1; last = mktime(&tm);
    if (last <= now - YEAR || first >= now + YEAR) { puts_(b, "{\"error\":\"only a year back and a year ahead can be looked at\"}"); return; }
    pthread_mutex_lock(&work);
    pthread_mutex_lock(&lock); load(); pthread_mutex_unlock(&lock);
    struct buf notes = { 0 };
    for (int i = 0; i < n; i++) {
        struct calendar *c = cal[i]; int bad = 0;
        if (!c->has || limit_now() - c->read_at > FRESH_S * 1000LL || c->about > now + 86400 || c->about < now - 86400) bad = read_again(c, l, why, sizeof why);
        if (bad) { puts_(&notes, notes.n ? "," : ""); puts_(&notes, "{\"calendar\":"); put_json(&notes, c->title); puts_(&notes, c->has ? ",\"only_as_it_was_a_while_ago\":" : ",\"not_read\":"); put_json(&notes, why); puts_(&notes, "}"); }
        if (!c->has) continue;
        s.from = i; read++; if (ical_each(c->has, first, last, search[0] ? search : NULL, found, &s)) s.bad = 1;
    }
    if (s.n) qsort(s.f, (size_t)s.n, sizeof *s.f, sooner);
    puts_(b, "{");
    if (read) {
        puts_(b, "\"events\":[");
        for (told = 0; told < s.n && told < TOLD; told++) {
            const struct ical_event *e = &s.f[told].e; long long end = e->all_day ? e->end - 43200 : e->end; struct tm x, z; local_time(stamp(e->start), &x); local_time(stamp(end), &z);
            int same = x.tm_yday == z.tm_yday && x.tm_year == z.tm_year;
            puts_(b, told ? ",{\"what\":" : "{\"what\":"); put_json(b, e->what[0] ? e->what : "(no title)");
            if (e->all_day) { when(b, "all_day", e->start, "%A %Y-%m-%d"); if (!same) when(b, "last_day", end, "%A %Y-%m-%d"); }
            else { when(b, "start", e->start, "%A %Y-%m-%d %H:%M"); if (end > e->start) when(b, "end", end, same ? "%H:%M" : "%A %Y-%m-%d %H:%M"); }
            if (e->where[0]) { puts_(b, ",\"where\":"); put_json(b, e->where); }
            if (n > 1) { puts_(b, ",\"calendar\":"); put_json(b, cal[s.f[told].from]->title); }
            puts_(b, "}");
        }
        puts_(b, "]");
        if (s.n > told || s.bad) puts_(b, ",\"note\":\"these are only the first: ask for fewer days or search\"");
        if (notes.n) puts_(b, ",");
    }
    if (notes.n) { puts_(b, "\"trouble\":["); put(b, notes.p, notes.n); puts_(b, "]"); }
    puts_(b, "}"); b->bad |= notes.bad;
    if (read) card(&s, days, search, first);
    pthread_mutex_unlock(&work);
    free(s.f); buf_free(&notes);
}
