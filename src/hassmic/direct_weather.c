/* The weather for the AIs (direct_weather.h): now, by the hour and by the day, and the same as a card on a Show's screen.  It remembers where the last few places are;
 * nothing else is kept */
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "direct_match.h"
#include "direct_own.h"
#include "direct_radio.h"
#include "direct_weather.h"
#include "direct_wire.h"
#include "http.h"
#include "screen.h"

/* ---------------------------------------------------------------- the weather: open-meteo.com, free and without a key */

/* Its two servers, the forecast's or the place search's; HASSMIC_WEATHER: one on this machine that stands in for both (tests/fake_direct_home.py) */
static const char *weather_at(int forecast) { const char *e = getenv("HASSMIC_WEATHER"); return e && *e ? e : forecast ? "https://api.open-meteo.com/v1" : "https://geocoding-api.open-meteo.com/v1"; }

#define WEB_MAX (64 * 1024)
static int keep(void *arg, const void *d, size_t n) { struct buf *b = arg; if (b->n + n > WEB_MAX) return 1; put(b, d, n); return b->bad; }
static int fetch(const char *url, const struct limit *l, struct buf *out, struct json *j)
{
    char err[200] = "";
    struct http r = { .url = url, .agent = "hassmic", .verify = 1, .connect_s = 6, .total_s = limit_s(limit_end(l, 15000)), .stop = l->stop, .data = keep, .arg = out };
    int rc = http_run(&r, err, sizeof err);
    if (rc || r.status != 200 || !out->p || json_parse(j, out->p, out->n)) { fprintf(stderr, "direct: weather: %s (HTTP %d)\n", err, r.status); return -1; }
    return 0;
}
/* The same for a screen (screen_card): the temperature now, and a line for each day */
static void weather_card(const struct json *j, const char *place)
{
    struct screen_card c = { .day = NO_DAY, .stays = 15 }; char d[24];
    const int now = json_get(j, 0, "current"), days = json_get(j, 0, "daily"), code = json_get(j, days, "weather_code"), most = json_get(j, days, "temperature_2m_max"), least = json_get(j, days, "temperature_2m_min");
    snprintf(c.title, sizeof c.title, "%s", place); snprintf(c.big, sizeof c.big, "%ld\u00b0", lround(json_num(j, json_get(j, now, "temperature_2m"), 0)));
    int w = json_first(j, code), hi = json_first(j, most), lo = json_first(j, least);
    JSON_EACH(j, json_get(j, days, "time"), t) {
        struct tm tm = { .tm_hour = 12, .tm_isdst = -1 }; struct screen_row *r = &c.row[c.n];
        if (c.n == 7 || w < 0 || hi < 0 || lo < 0) break;
        json_str(j, t, d, sizeof d); if (sscanf(d, "%4d-%2d-%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3) break;
        tm.tm_year -= 1900; tm.tm_mon--; mktime(&tm);        /* (for its weekday) */
        const int k = (int)json_int(j, w, -1);
        own_say(r->left, sizeof r->left, k < 0 ? OWN_NONE : k < 2 ? OWN_CARD_CLEAR : k < 45 ? OWN_CARD_CLOUDS : k < 51 ? OWN_CARD_FOG : (k > 70 && k < 80) || k == 85 || k == 86 ? OWN_CARD_SNOW
                                       : k < 95 ? OWN_CARD_RAIN : OWN_CARD_THUNDER, NULL, NULL);
        snprintf(r->right, sizeof r->right, "%ld\u00b0 / %ld\u00b0", lround(json_num(j, hi, 0)), lround(json_num(j, lo, 0)));
        r->day = tm.tm_wday; r->state = c.n++ ? ROW_PLAIN : ROW_NOW;
        w = json_next(j, code, w); hi = json_next(j, most, hi); lo = json_next(j, least, lo);
    }
    if (now >= 0) screen_card(&c);
}
/* What the search said of the last few places, by what was asked and in which language: a town does not move, and the search is the far server and the
 * slower half of a forecast.  In memory only, the oldest goes first */
#define PLACES 8
struct town { char asked[150], name[120], country[80], cc[3]; double lat, lon; };
static struct town places[PLACES]; static int places_next; static pthread_mutex_t places_lock = PTHREAD_MUTEX_INITIALIZER;
static int place_known(const char *asked, struct town *p)
{
    int at = 0;
    pthread_mutex_lock(&places_lock);
    while (at < PLACES && strcasecmp(places[at].asked, asked)) at++;
    if (at < PLACES) *p = places[at];
    pthread_mutex_unlock(&places_lock);
    return at < PLACES;
}
static void place_keep(const struct town *p) { pthread_mutex_lock(&places_lock); places[places_next] = *p; places_next = (places_next + 1) % PLACES; pthread_mutex_unlock(&places_lock); }

void get_weather(const struct json *a, int args, const char *home, const struct limit *l, struct buf *b)
{
    char place[120], cc[3], town[4], in[20] = "", *comma; struct buf u = { 0 }, o = { 0 }; struct json j = { 0 }; struct town p;
    text_of(a, json_get(a, args, "place"), place, sizeof place);
    if (!place[0]) snprintf(place, sizeof place, "%s", home);
    if (!place[0]) { put_error(b, "the speaker does not know where it is: say that its town can be saved on the AI page, then ask which town is meant"); return; }
    /* asked in the household's language: its "Wien" is Vienna, and without one a Wien in the United States.  The search takes two letters */
    own_language(in); in[strcspn(in, "-")] = 0;
    if (strlen(in) != 2 || !isalpha((unsigned char)in[0]) || !isalpha((unsigned char)in[1])) in[0] = 0;
    for (char *c = in; *c; c++) *c = (char)tolower((unsigned char)*c);
    memset(&p, 0, sizeof p); snprintf(p.asked, sizeof p.asked, "%s %s", in, place);
    if (!place_known(p.asked, &p)) {
        if ((comma = strchr(place, ','))) *comma = 0;       /* "Toronto, Canada": the search knows the town alone */
        putf(&u, "%s/search?count=5&name=", weather_at(0)); url_word(&u, place);
        if (in[0]) putf(&u, "&language=%s", in);
        if (fetch(u.p, l, &o, &j)) { put_error(b, "the weather service cannot be reached"); goto out; }
        int all = json_get(&j, 0, "results"), hit = json_first(&j, all);
        if (hit < 0) { put_error(b, "no such place was found"); goto out; }
        if (comma) {
            const char *more = comma + 1; char v[80]; more += strspn(more, " ");
            static const char *const f[] = { "country", "country_code", "admin1" }; int found = 0;
            JSON_EACH(&j, all, k) for (int i = 0; i < 3 && !found; i++) if (json_str(&j, json_get(&j, k, f[i]), v, sizeof v) && !strcasecmp(v, more)) { hit = k; found = 1; }
        }
        p.lat = json_num(&j, json_get(&j, hit, "latitude"), 0); p.lon = json_num(&j, json_get(&j, hit, "longitude"), 0);
        json_str(&j, json_get(&j, hit, "name"), p.name, sizeof p.name); json_str(&j, json_get(&j, hit, "country"), p.country, sizeof p.country); json_str(&j, json_get(&j, hit, "country_code"), p.cc, sizeof p.cc);
        place_keep(&p);
        json_free(&j); memset(&j, 0, sizeof j); buf_free(&o); buf_free(&u);
    }
    /* degrees and speeds as at home, wherever the place is; a home that never said where it is: as that place has them */
    radio_home(cc, town, sizeof town);
    const int us = !strcmp(cc[0] ? cc : p.cc, "US");
    putf(&u, "%s/forecast?latitude=%.4f&longitude=%.4f&timezone=auto&forecast_days=8%s", weather_at(1), p.lat, p.lon, us ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");
    puts_(&u, "&current=temperature_2m,apparent_temperature,precipitation,weather_code,wind_speed_10m&hourly=temperature_2m,precipitation_probability&forecast_hours=48"
              "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset");
    if (fetch(u.p, l, &o, &j)) { put_error(b, "the weather service cannot be reached"); goto out; }
    puts_(b, "{\"place\":"); put_json(b, p.name); puts_(b, ",\"country\":"); put_json(b, p.country);
    const long long ahead = json_int(&j, json_get(&j, 0, "utc_offset_seconds"), 86400);     /* (the time in "current" is that of the weather, up to 15 minutes old) */
    if (ahead > -86400 && ahead < 86400) { time_t t = time(NULL) + (time_t)ahead; struct tm tm; char s[60]; gmtime_r(&t, &tm); strftime(s, sizeof s, "%A %Y-%m-%d %H:%M", &tm); puts_(b, ",\"local_time\":"); put_json(b, s); }
    puts_(b, ",\"weather_code\":\"WMO code: 0 clear, 1-3 more and more clouds, 45-48 fog, 51-57 drizzle, 61-67 rain, 71-77 snow, 80-82 showers, 85-86 snow showers, 95-99 thunderstorm\",\"forecast\":");
    put(b, o.p, o.n); puts_(b, "}");
    weather_card(&j, p.name);
out:
    json_free(&j); buf_free(&u); buf_free(&o);
}
