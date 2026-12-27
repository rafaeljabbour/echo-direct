#include "direct_events.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is(const char *l, size_t n, const char *name) { return n == strlen(name) && !memcmp(l, name, n); }
static int line_over(struct events *e)      /* as events_take */
{
    const char *l = e->line.p; const size_t n = e->line.n, name = n ? strcspn(l, ":") : 0, at = name + (name < n) + (name + 1 < n && l[name + 1] == ' ');
    e->line.n = 0;
    if (!n) {
        memcpy(e->id, e->next, sizeof e->id);
        const int over = e->data.n && e->event(e->arg, &e->data); e->data.n = 0; return over;
    }
    if (is(l, name, "data")) { if (e->data.n) put(&e->data, "\n", 1); put(&e->data, l + at, n - at); }
    else if (is(l, name, "id")) {
        int fits = n - at < sizeof e->next; for (size_t i = at; i < n; i++) fits &= l[i] >= 0x20 && l[i] < 0x7f;
        snprintf(e->next, sizeof e->next, "%s", fits ? l + at : "");
    }
    else if (is(l, name, "retry") && isdigit((unsigned char)l[at])) e->retry_ms = strtol(l + at, NULL, 10);
    return e->data.bad ? -1 : 0;
}
int events_take(struct events *e, const void *d, size_t n)
{
    for (const char *p = d, *end = p + n; p < end; p++) {
        const char *s = p; const int half = e->cr && *p == '\n';
        while (p < end && *p != '\n' && *p != '\r') p++;
        put(&e->line, s, (size_t)(p - s)); e->cr = p < end && *p == '\r';
        if (e->line.bad || e->line.n + e->data.n > e->most) return -1;
        int rc = p < end && !half ? line_over(e) : 0; if (rc) return rc;
    }
    return 0;
}
int events_end(struct events *e) { int rc = e->line.n ? line_over(e) : 0; return rc ? rc : line_over(e); }
void events_again(struct events *e) { e->line.n = e->data.n = 0; e->cr = 0; memcpy(e->next, e->id, sizeof e->next); }
void events_free(struct events *e) { buf_free(&e->line); buf_free(&e->data); }
