/* Times are counted in seconds as a clock on the wall would show them ("naive": days since 1970 times 86400, no zone), with the zone
 * beside them, and become unix time only when somebody asks.  Rules (RRULE) are asked of one day after the other: "is it on this day?",
 * which needs no list of dates and gives the same answer from wherever one begins. */
#include "ical.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define DAY 86400LL
#define LINE_MAX_ 4096                      /* of a line that was folded, the rest is left out */
#define KEEP 5000                           /* entries */
#define WORK 20000000L                      /* days looked at to read a calendar, and again for each question: a file can ask for any number of them */
enum { UTC = -1, HERE = -2, DATE = -3 };    /* or the zone's place in the list */

struct moment { long long at; int zone; };
struct rule {
    char freq; int interval, count, wkst, ndays, nmdays, npos, months, until_on; struct moment until; long last;     /* months: bits; last: the day COUNT ends on */
    struct { signed char nth, wday; } days[14]; signed char mdays[31]; short pos[8];
};
struct list { struct moment *m; int n; };
struct onset { long long at; long from, to; struct rule r; };
struct zone { char id[80]; struct onset *on; int n; };
struct entry { uint64_t uid; struct moment start, end, instead; long long took; int has_end, has_took, is_instead, gone; char *what, *where; struct rule r; struct list out, more; };        /* more: days the rule does not give */
struct ical {
    long long from, to; int bad, begun, ended, in, deep;        /* in: 'E' an event, 'Z' a zone, 'O' one of its onsets; deep: inside something else */
    char line[LINE_MAX_]; size_t n; int whole;
    struct zone *zones; int nzones, zone; struct onset on; struct list more;
    struct entry e, *all; int nall; long work;
};

/* ---------------------------------------------------------------- days */

static long day_of(int y, int m, int d) { y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468; }
static void date_of(long z, int *y, int *m, int *d)
{
    z += 719468; long era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1); *m = (int)(mp + (mp < 10 ? 3 : -9)); *y = (int)(yoe + era * 400 + (*m <= 2));
}
static int wday_of(long d) { return (int)(((d + 4) % 7 + 7) % 7); }      /* 0: Sunday */
static long day_at(long long t) { return (long)(t >= 0 ? t / DAY : -((-t + DAY - 1) / DAY)); }

/* ---------------------------------------------------------------- rules */

static int on_mday(const struct rule *r, long d, long last, int mday) { for (int i = 0; i < r->nmdays; i++) if (r->mdays[i] == mday || (r->mdays[i] < 0 && last - d + 1 == -r->mdays[i])) return 1; return 0; }     /* LAST: the month's */
/* D is one the rule names inside its month, or its year (FIRST to LAST) */
static int named(const struct rule *r, long d, long first, long last, int mday, int mday0)
{
    int ok = !r->ndays;
    if (r->nmdays) { if (!on_mday(r, d, last, mday)) return 0; }
    else if (!r->ndays) return mday == mday0;
    for (int i = 0; i < r->ndays; i++) if (r->days[i].wday == wday_of(d)) ok |= !r->days[i].nth || r->days[i].nth == (d - first) / 7 + 1 || -r->days[i].nth == (last - d) / 7 + 1;
    return ok;
}
/* Something that began on day START and repeats by R is on day D (UNTIL and COUNT aside); its first day counts whatever the rule says */
static int on_day(struct ical *c, const struct rule *r, long start, long d)
{
    c->work++;
    int y, m, md, y0, m0, md0, hit = !r->ndays, wd = wday_of(d);
    if (d <= start) return d == start;
    if (!r->freq) return 0;
    if (r->freq == 'D' && (d - start) % r->interval) return 0;
    if (r->freq == 'W' && (((d - (wd - r->wkst + 7) % 7) - (start - (wday_of(start) - r->wkst + 7) % 7)) / 7) % r->interval) return 0;
    date_of(d, &y, &m, &md);
    if (r->months && !(r->months >> m & 1)) return 0;
    if (r->freq == 'D' || r->freq == 'W') {
        if (r->freq == 'W' && !r->ndays) return wd == wday_of(start);
        for (int i = 0; i < r->ndays; i++) hit |= r->days[i].wday == wd;
        if (hit && r->nmdays) hit = on_mday(r, d, day_of(y + m / 12, m % 12 + 1, 1) - 1, md);
        return hit;
    }
    date_of(start, &y0, &m0, &md0);
    if (r->freq == 'M' ? ((y - y0) * 12 + m - m0) % r->interval : (y - y0) % r->interval) return 0;
    int year = r->freq == 'Y' && !r->months && r->ndays && !r->nmdays;      /* ("the 20th Monday": of the year) */
    if (r->freq == 'Y' && !r->months && !r->ndays && !r->nmdays && m != m0) return 0;
    long first = year ? day_of(y, 1, 1) : day_of(y, m, 1), last = year ? day_of(y + 1, 1, 1) - 1 : day_of(y + m / 12, m % 12 + 1, 1) - 1;
    if (!named(r, d, first, last, md, md0)) return 0;
    if (!r->npos) return 1;
    int before = 0, after = 0; c->work += last - first;
    for (long k = first; k <= last; k++) if (named(r, k, first, last, (int)(k - first) + 1, md0)) { before += k <= d; after += k >= d; }
    for (int i = 0; i < r->npos; i++) if (r->pos[i] == before || -r->pos[i] == after) return 1;
    return 0;
}
/* The day of the COUNTth time */
static void count_out(struct ical *c, struct rule *r, long start)
{
    int left = r->count; r->last = start;
    for (long d = start; left && d < start + 40000 && c->work < WORK; d++) if (on_day(c, r, start, d)) { r->last = d; left--; }
}

/* ---------------------------------------------------------------- unix time */

/* The Echo's time_t has 32 bits, 1902 to 2037: a year outside is asked as one inside that has the same days of the week */
static long long here(struct ical *c, long long naive)
{
    c->work += 30;                          /* (as slow as so many days) */
    int y, m, d; long day = day_at(naive); struct tm t = { 0 }; date_of(day, &y, &m, &d);
    int as = y > 2037 || y < 1902 ? 2010 + ((y - 2010) % 28 + 28) % 28 : y;
    t.tm_year = as - 1900; t.tm_mon = m - 1; t.tm_mday = d; t.tm_sec = (int)(naive - day * DAY); t.tm_isdst = -1;
    t.tm_hour = t.tm_sec / 3600; t.tm_min = t.tm_sec % 3600 / 60; t.tm_sec %= 60;
    return (long long)mktime(&t) + (day - day_of(as, m, d)) * DAY;
}
/* Seconds east of UTC in Z when its clocks show AT: what the last change before it made them */
static long offset(struct ical *c, const struct zone *z, long long at)
{
    long long best = 0; const struct onset *is = NULL, *first = NULL;
    for (int i = 0; i < z->n; i++) {
        c->work++; const struct onset *o = &z->on[i]; long s = day_at(o->at); long long tod = o->at - s * DAY, when = o->at;
        if (!first || o->at < first->at) first = o;
        if (o->at > at) continue;
        if (o->r.freq) for (long d = day_at(at); d > s && d > day_at(at) - 800 && c->work < WORK; d--) if (d * DAY + tod <= at && on_day(c, &o->r, s, d) && (!o->r.until_on || d * DAY + tod - o->from <= o->r.until.at)) { when = d * DAY + tod; break; }
        if (!is || when > best) { is = o; best = when; }
    }
    return is ? is->to : first ? first->from : 0;
}
static long long unix_of(struct ical *c, struct moment m)
{
    if (m.zone == UTC) return m.at;
    if (m.zone < 0 || !c->zones[m.zone].n) return here(c, m.at);
    return m.at - offset(c, &c->zones[m.zone], m.at);
}

/* ---------------------------------------------------------------- a line */

static int two(const char *s) { return isdigit((unsigned char)s[0]) && isdigit((unsigned char)s[1]) ? (s[0] - '0') * 10 + s[1] - '0' : -1; }
/* 20261224 or 20261224T180000, with Z: 0, and the zone where S says it */
static int moment(const char *s, struct moment *m, int zone)
{
    int c = two(s) < 0 ? -1 : two(s + 2), mo = c < 0 ? -1 : two(s + 4), d = mo < 0 ? -1 : two(s + 6), h, mi, se;
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return -1;
    m->at = day_of(two(s) * 100 + c, mo, d) * DAY; m->zone = DATE;
    if (s[8] != 'T') return 0;
    if ((h = two(s + 9)) < 0 || (mi = two(s + 11)) < 0 || (se = two(s + 13)) < 0) return -1;
    m->at += h * 3600 + mi * 60 + (se > 59 ? 59 : se); m->zone = s[15] == 'Z' ? UTC : zone;
    return 0;
}
static int list_of(const char *v, int lo, int hi, int cap, void (*set)(struct rule *, int, int), struct rule *r)
{
    int n = 0;
    while (*v && n < cap) { char *e; long x = strtol(v, &e, 10); if (e == v) break; if (x >= lo && x <= hi && x) set(r, n++, (int)x); v = *e == ',' ? e + 1 : ""; }
    return n;
}
static void set_mday(struct rule *r, int i, int x) { r->mdays[i] = (signed char)x; }
static void set_pos(struct rule *r, int i, int x) { r->pos[i] = (short)x; }
static void set_month(struct rule *r, int i, int x) { (void)i; r->months |= 1 << x; }
static int wday_named(const char *s) { static const char days[] = "SUMOTUWETHFRSA"; for (int i = 0; i < 7; i++) if (!strncasecmp(days + 2 * i, s, 2)) return i; return -1; }
static void rule_of(const char *s, struct rule *r)
{
    char k[16], v[200]; int odd = 0; memset(r, 0, sizeof *r); r->interval = 1; r->wkst = 1;
    for (int n; sscanf(s, "%15[^=;]=%199[^;]%n", k, v, &n) == 2; s += n + (s[n] == ';')) {
        if (!strcasecmp(k, "FREQ")) { r->freq = (char)toupper((unsigned char)v[0]); odd |= !strchr("DWMY", r->freq) || !strncasecmp(v, "MINUTELY", 8); }
        else if (!strcasecmp(k, "INTERVAL")) { r->interval = atoi(v); if (r->interval < 1 || r->interval > 10000) r->interval = 1; }
        else if (!strcasecmp(k, "COUNT")) r->count = atoi(v) > 0 ? atoi(v) : 1;
        else if (!strcasecmp(k, "UNTIL")) r->until_on = !moment(v, &r->until, HERE);
        else if (!strcasecmp(k, "WKST")) { if (wday_named(v) >= 0) r->wkst = wday_named(v); }
        else if (!strcasecmp(k, "BYMONTH")) list_of(v, 1, 12, 12, set_month, r);
        else if (!strcasecmp(k, "BYMONTHDAY")) r->nmdays = list_of(v, -31, 31, 31, set_mday, r);
        else if (!strcasecmp(k, "BYSETPOS")) r->npos = list_of(v, -366, 366, 8, set_pos, r);
        else if (!strcasecmp(k, "BYDAY")) for (char *p = v; *p && r->ndays < 14; ) {
            char *e; long nth = strtol(p, &e, 10); int w = wday_named(e);
            if (w >= 0) { r->days[r->ndays].nth = (signed char)(nth < -53 || nth > 53 ? 0 : nth); r->days[r->ndays++].wday = (signed char)w; }
            if (!(p = strchr(p, ','))) break;
            p++;
        }
        else if (!strncasecmp(k, "BY", 2)) odd = 1;         /* (by hour, week number or day of the year: once, on its first day, rather than wrong) */
        if (!s[n]) break;
    }
    if (odd) memset(r, 0, sizeof *r);
}
static long offset_of(const char *s) { if (!*s) return 0; int h = two(s + 1), m = h < 0 ? -1 : two(s + 3), x = m < 0 ? 0 : h * 3600 + m * 60 + (two(s + 5) > 0 ? two(s + 5) : 0); return *s == '-' ? -x : x; }
static long long duration(const char *s)        /* P1DT2H30M, P2W */
{
    long long t = 0; int minus = *s == '-', clock = 0; s += *s == '-' || *s == '+';
    if (*s++ != 'P') return 0;
    while (*s) {
        if (*s == 'T') { clock = 1; s++; continue; }
        char *e; long n = strtol(s, &e, 10); if (e == s || n < 0 || n > 100000) break;
        t += n * (*e == 'W' ? 7 * DAY : *e == 'D' ? DAY : *e == 'H' ? 3600 : *e == 'M' && clock ? 60 : *e == 'S' ? 1 : 0);
        s = *e ? e + 1 : e;
    }
    return minus ? 0 : t;
}
static char *text_of(const char *v, size_t max)
{
    char *o = malloc(max + 1); size_t n = 0;
    if (!o) return NULL;
    for (; *v && n < max; v++) {
        char ch = *v;
        if (ch == '\\' && v[1]) { ch = *++v; if (ch == 'n' || ch == 'N') ch = ' '; }
        if ((unsigned char)ch < 0x20) ch = ' ';
        if (ch == ' ' && (!n || o[n - 1] == ' ')) continue;
        o[n++] = ch;
    }
    if (*v) while (n && ((unsigned char)o[n - 1] & 0xc0) == 0x80) n--;        /* (no half character at the end) */
    if (*v && n && (unsigned char)o[n - 1] >= 0xc0) n--;
    o[n] = 0;
    return o;
}
static uint64_t hash_of(const char *s) { uint64_t h = 1469598103934665603ULL; for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ULL; return h; }
static int zone_named(struct ical *c, const char *id)
{
    for (int i = 0; i < c->nzones; i++) if (!strcmp(c->zones[i].id, id)) return i;
    struct zone *z = c->nzones < 500 ? realloc(c->zones, (size_t)(c->nzones + 1) * sizeof *z) : NULL;
    if (!z) return HERE;
    c->zones = z; memset(&z[c->nzones], 0, sizeof *z); snprintf(z[c->nzones].id, sizeof z->id, "%s", id);
    return c->nzones++;
}

/* ---------------------------------------------------------------- what the file has */

static void entry_free(struct entry *e) { free(e->what); free(e->where); free(e->out.m); free(e->more.m); memset(e, 0, sizeof *e); }
static void moments(const char *v, int zone, struct list *l)
{
    for (; v && *v; v = strchr(v, ',') ? strchr(v, ',') + 1 : NULL) {
        struct moment m, *o; if (moment(v, &m, zone) || l->n == 2000 || !(o = realloc(l->m, (size_t)(l->n + 1) * sizeof *o))) return;
        l->m = o; o[l->n++] = m;
    }
}
static void onset_done(struct ical *c)
{
    struct zone *z = c->zone >= 0 ? &c->zones[c->zone] : NULL;
    for (int i = -1; z && i < c->more.n && z->n < 1000; i++) {
        struct onset *o = realloc(z->on, (size_t)(z->n + 1) * sizeof *o); if (!o) break;
        z->on = o; o += z->n++; *o = c->on;
        if (i >= 0) { o->at = c->more.m[i].at; memset(&o->r, 0, sizeof o->r); }
    }
    free(c->more.m); c->more = (struct list){ NULL, 0 };
}
static void entry_done(struct ical *c)
{
    struct entry *e = &c->e; long long last;
    if (e->start.zone == DATE && !e->start.at) { entry_free(e); return; }     /* (none) */
    long long took = e->has_end ? e->end.at - e->start.at : e->has_took ? e->took : e->start.zone == DATE ? DAY : 0;
    if (e->has_end && e->end.zone != e->start.zone) took = -1;                /* (worked out with the zones, which may come later) */
    e->took = took;
    if (e->r.count) count_out(c, &e->r, day_at(e->start.at));
    if (c->work >= WORK) c->bad = 1;
    last = e->r.count ? (e->r.last + 1) * DAY : e->r.until_on ? e->r.until.at + DAY : e->r.freq ? c->to : e->start.at;
    /* one instead of another is kept whenever it is on, or it would be found at both times */
    if (!e->is_instead && !e->more.n && (e->start.at > c->to + 2 * DAY || last + (took > 0 ? took : 2 * DAY) < c->from - 2 * DAY)) { entry_free(e); return; }
    if (c->nall % 64 == 0) { struct entry *a = c->nall < KEEP ? realloc(c->all, (size_t)(c->nall + 64) * sizeof *a) : NULL; if (!a) { c->bad = 1; entry_free(e); return; } c->all = a; }
    c->all[c->nall++] = *e; memset(e, 0, sizeof *e);
}
static void take_line(struct ical *c)
{
    char *l = c->line, *v = l, zone[80] = "", name[24]; int quoted = 0, z = HERE;
    if (!c->begun) { const char *b = l; if (!strncmp(b, "\xef\xbb\xbf", 3)) b += 3; if (strncasecmp(b, "BEGIN:VCALENDAR", 15)) { if (*b) c->bad = 1; return; } c->begun = 1; return; }
    for (; *v && (quoted || *v != ':'); v++) if (*v == '"') quoted = !quoted;
    if (!*v) return;
    *v++ = 0; snprintf(name, sizeof name, "%.*s", (int)strcspn(l, ";"), l);
    if (!strcasecmp(name, "BEGIN")) {
        if (c->deep || (c->in && c->in != 'Z')) { c->deep++; return; }
        if (c->in == 'Z') { c->in = 'O'; memset(&c->on, 0, sizeof c->on); }
        else if (!strcasecmp(v, "VEVENT")) { c->in = 'E'; entry_free(&c->e); c->e.start.zone = DATE; }
        else if (!strcasecmp(v, "VTIMEZONE")) { c->in = 'Z'; c->zone = -1; }
        else c->deep++;
        return;
    }
    if (!strcasecmp(name, "END")) {
        if (c->deep) c->deep--;
        else if (c->in == 'O') { c->in = 'Z'; onset_done(c); }
        else if (c->in == 'E') { c->in = 0; entry_done(c); }
        else if (c->in == 'Z') c->in = 0;
        else c->ended = !strcasecmp(v, "VCALENDAR");
        return;
    }
    if (c->deep || !c->in) return;
    if (c->in == 'Z') { if (!strcasecmp(name, "TZID")) { c->zone = zone_named(c, v); if (c->zone >= 0 && c->zones[c->zone].n) c->zone = -1; } return; }
    if (c->in == 'O') {
        struct moment m;
        if (!strcasecmp(name, "DTSTART")) { if (!moment(v, &m, HERE)) c->on.at = m.at; }
        else if (!strcasecmp(name, "TZOFFSETFROM")) c->on.from = offset_of(v);
        else if (!strcasecmp(name, "TZOFFSETTO")) c->on.to = offset_of(v);
        else if (!strcasecmp(name, "RDATE")) moments(v, HERE, &c->more);
        else if (!strcasecmp(name, "RRULE")) { rule_of(v, &c->on.r); if (c->on.r.until_on && c->on.r.until.zone == DATE) c->on.r.until.at += DAY; }
        return;
    }
    struct entry *e = &c->e; const char *p = strcasestr(l, ";TZID=");
    if (!strcasecmp(name, "UID")) e->uid = hash_of(v);
    else if (!strcasecmp(name, "SUMMARY")) { free(e->what); e->what = text_of(v, 160); }
    else if (!strcasecmp(name, "LOCATION")) { free(e->where); e->where = text_of(v, 120); }
    else if (!strcasecmp(name, "STATUS")) e->gone = !strcasecmp(v, "CANCELLED");
    else if (!strcasecmp(name, "RRULE")) rule_of(v, &e->r);
    else if (!strcasecmp(name, "DURATION")) { e->took = duration(v); e->has_took = 1; }
    else {
        int start = !strcasecmp(name, "DTSTART"), end = !strcasecmp(name, "DTEND"), out = !strcasecmp(name, "EXDATE"), more = !strcasecmp(name, "RDATE"), instead = !strcasecmp(name, "RECURRENCE-ID");
        if (!start && !end && !out && !more && !instead) return;
        if (p) { p += 6; if (*p == '"') snprintf(zone, sizeof zone, "%.*s", (int)strcspn(p + 1, "\""), p + 1); else snprintf(zone, sizeof zone, "%.*s", (int)strcspn(p, ";"), p); z = zone_named(c, zone); }
        if (start) { if (moment(v, &e->start, z)) e->start = (struct moment){ 0, DATE }; }
        else if (end) e->has_end = !moment(v, &e->end, z);
        else if (instead) e->is_instead = !moment(v, &e->instead, z);
        else moments(v, z, out ? &e->out : &e->more);
    }
}

/* ---------------------------------------------------------------- for others */

struct ical *ical_new(long long from, long long to) { struct ical *c = calloc(1, sizeof *c); if (c) { c->from = from; c->to = to; } return c; }
int ical_feed(struct ical *c, const void *d, size_t n)
{
    for (const char *p = d; n-- && !c->bad; p++) {
        if (c->whole) {                     /* the line is over, unless this one goes on with it */
            c->whole = 0;
            if (*p == ' ' || *p == '\t') continue;
            c->line[c->n] = 0; take_line(c); c->n = 0;
        }
        if (*p == '\n') c->whole = 1;
        else if (*p != '\r' && *p && c->n < sizeof c->line - 1) c->line[c->n++] = *p;
    }
    return c->bad ? -1 : 0;
}
int ical_done(struct ical *c)
{
    c->line[c->n] = 0; if (!c->bad && c->n) take_line(c);
    c->n = 0; entry_free(&c->e); free(c->more.m); c->more = (struct list){ NULL, 0 };
    return c->bad || !c->ended ? -1 : c->nall;
}
static int has(const char *text, const char *search) { return text && strcasestr(text, search) != NULL; }
struct ask { struct ical *c; long long from, to; int (*each)(void *, const struct ical_event *); void *arg; };
static int same(struct ical *c, struct moment m, long d, long long t) { long off = day_at(m.at) - d; return m.zone == DATE ? !off : off >= -2 && off <= 2 && unix_of(c, m) == t; }
/* E, begun at AT: told, if it is still in the asked time and was not taken out or moved */
static void once(const struct ask *q, const struct entry *e, struct moment at)
{
    struct ical *c = q->c; long d = day_at(at.at); c->work += (e->out.n + c->nall) / 8; long long start = unix_of(c, at), end;
    if (e->took < 0) end = start + (unix_of(c, e->end) - unix_of(c, e->start));
    else end = e->has_took && at.zone != DATE ? start + e->took : unix_of(c, (struct moment){ at.at + e->took, at.zone });        /* (from 9 to 5 also when the clocks change in between) */
    if (end < start) end = start;
    if (start >= q->to || (end <= q->from && !(end == start && start == q->from))) return;
    for (int k = 0; k < e->out.n; k++) if (same(c, e->out.m[k], d, start)) return;
    if (!e->is_instead) for (int k = 0; k < c->nall; k++) if (c->all[k].is_instead && c->all[k].uid == e->uid && same(c, c->all[k].instead, d, start)) return;
    if (q->each(q->arg, &(struct ical_event){ start, end, at.zone == DATE, e->what ? e->what : "", e->where ? e->where : "" })) c->work = WORK;
}
int ical_each(struct ical *c, long long from, long long to, const char *search, int (*each)(void *, const struct ical_event *), void *arg)
{
    const struct ask q = { c, from, to, each, arg }; tzset(); c->work = 0;
    for (int i = 0; i < c->nall && c->work < WORK; i++) {
        const struct entry *e = &c->all[i]; long s = day_at(e->start.at), stop = day_at(to) + 2, d = day_at(from) - 2 - (long)((e->took > 0 ? e->took : e->took < 0 ? e->end.at - e->start.at : 0) / DAY);
        struct moment until = e->r.until;
        if (e->gone || (search && !has(e->what, search) && !has(e->where, search))) continue;
        if (until.zone == HERE) until.zone = e->start.zone;
        if (d < s) d = s;
        if (e->r.count && stop > e->r.last) stop = e->r.last;
        if (e->r.until_on && stop > day_at(until.at) + 2) stop = day_at(until.at) + 2;
        for (; d <= stop && (e->r.freq || d == s) && c->work < WORK; d++) {
            struct moment at = { e->start.at + (d - s) * DAY, e->start.zone };
            if (!on_day(c, &e->r, s, d)) continue;
            if (e->r.until_on && d > s && (until.zone == DATE || at.zone == DATE ? d > day_at(until.at) : unix_of(c, at) > unix_of(c, until))) break;
            once(&q, e, at);
        }
        for (int k = 0; k < e->more.n && c->work < WORK; k++) if (e->more.m[k].zone != DATE || e->start.zone == DATE) once(&q, e, e->more.m[k]);
    }
    return c->work < WORK ? 0 : -1;
}
void ical_free(struct ical *c)
{
    if (!c) return;
    for (int i = 0; i < c->nall; i++) entry_free(&c->all[i]);
    for (int i = 0; i < c->nzones; i++) free(c->zones[i].on);
    entry_free(&c->e); free(c->more.m); free(c->all); free(c->zones); free(c);
}
