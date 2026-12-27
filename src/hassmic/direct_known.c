/* The names that somebody may say to this Echo.  See direct_known.h */
#include <string.h>
#include <strings.h>
#include "direct_known.h"
#include "json.h"

#define OWNERS 12
static names_fn *owner[OWNERS]; static int owners;
void known_by(names_fn *const *who, int n) { for (owners = 0; owners < n && owners < OWNERS; owners++) owner[owners] = who[owners]; }

static void add(struct known *k, const struct json *j, int t)
{
    char raw[KNOWN_LONG * 4], *out = k->text[k->n]; size_t n = 0; int words = 0;
    if (json_type(j, t) != J_STR || !json_str(j, t, raw, sizeof raw)) return;
    for (const char *c = raw; *c; c++) {
        const int gap = (unsigned char)*c <= ' ' || *c == 0x7f || strchr("<>{}[]\\", *c) != NULL;
        if (gap && (!n || out[n - 1] == ' ')) continue;
        if (n == KNOWN_LONG) { if (gap) continue; return; }
        words += !gap && (!n || out[n - 1] == ' '); out[n++] = gap ? ' ' : *c;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
    if (!n || words > KNOWN_WORDS) return;
    for (int i = 0; i < k->n; i++) if (!strcasecmp(k->text[i], out)) return;
    k->name[k->n++] = out;
}
void known_now(struct known *k)
{
    struct json j[OWNERS]; struct buf b[OWNERS]; int at[OWNERS], more = 0;
    memset(j, 0, sizeof j); memset(b, 0, sizeof b); k->n = 0;
    for (int i = 0; i < owners; i++) {
        puts_(&b[i], "["); owner[i](&b[i]); puts_(&b[i], "]");
        at[i] = b[i].bad || json_parse(&j[i], b[i].p, b[i].n) ? -1 : json_first(&j[i], 0); more |= at[i] >= 0;
    }
    while (more) {
        more = 0;
        for (int i = 0; i < owners && k->n < KNOWN_MAX; i++) if (at[i] >= 0) { add(k, &j[i], at[i]); at[i] = json_next(&j[i], 0, at[i]); more |= at[i] >= 0; }
        if (k->n == KNOWN_MAX) break;
    }
    for (int i = 0; i < owners; i++) { json_free(&j[i]); buf_free(&b[i]); }
}
