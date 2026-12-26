#include "direct_trust.h"
#include <stdio.h>
#include <string.h>
#include "direct_wire.h"
#include "trust.h"

static void member(struct buf *b, const char *key, const char *v) { puts_(b, ",\""); puts_(b, key); puts_(b, "\":"); put_json(b, v); }
void certs_put(struct buf *b)
{
    struct trust t; puts_(b, "[");
    for (int i = 0; trust_get(i, &t); i++) {
        puts_(b, i ? ",{\"at\":" : "{\"at\":"); put_json(b, t.at); member(b, "pin", t.pin); member(b, "now", t.now); member(b, "names", t.names); member(b, "until", t.until);
        puts_(b, t.known ? ",\"known\":true" : ",\"known\":false"); puts_(b, t.good ? ",\"good\":true}" : ",\"good\":false}");
    }
    puts_(b, "]");
}
void certs_page(const char *text, char *err, size_t cap)
{
    char at[TRUST_AT], print[TRUST_PRINT] = ""; int off = !strncmp(text, "untrust ", 8), l = snprintf(at, sizeof at, "%.*s", (int)strcspn(text + (off ? 8 : 6), " "), text + (off ? 8 : 6));
    const char *rest = text + (off ? 8 : 6) + l, *why;
    if (l >= (int)sizeof at || (off ? *rest != 0 : *rest != ' ' || strlen(rest + 1) != sizeof print - 1)) { snprintf(err, cap, "bad request"); return; }
    if (!off) memcpy(print, rest + 1, sizeof print);
    if ((why = off ? trust_drop(at) : trust_add(at, print))) { snprintf(err, cap, "%s", why); return; }
    wire_rest();                            /* (one that stands open was let in by what counted before) */
    fprintf(stderr, "web: the certificate of a server at home is %s\n", off ? "no longer trusted" : "trusted from now on");
}
void certs_give(struct buf *b)
{
    struct trust t; int c = 0; puts_(b, "[");
    for (int i = 0; trust_get(i, &t); i++) if (t.pin[0]) { puts_(b, c++ ? ",{\"at\":" : "{\"at\":"); put_json(b, t.at); member(b, "pin", t.pin); puts_(b, "}"); }
    puts_(b, "]");
}
void certs_take(const struct json *j, int list)
{
    char at[TRUST_AT + 1], pin[TRUST_PRINT + 1];
    JSON_EACH(j, list, k) if (json_str(j, json_get(j, k, "at"), at, sizeof at) && json_str(j, json_get(j, k, "pin"), pin, sizeof pin)) trust_take(at, pin);
    wire_rest();
}
