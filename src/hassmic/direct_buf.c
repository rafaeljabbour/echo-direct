/* Text that grows, for direct mode's requests, and the few things that are done to text on its way in and out */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_buf.h"
#include "json.h"

#ifdef BUF_GUARD        /* the fuzzer's build: the room to spare is shut to all but put(), so what reads past the text is seen */
#include <sanitizer/asan_interface.h>
#define OPEN(b) __asan_unpoison_memory_region((b)->p, (b)->cap)
#define SHUT(b) __asan_poison_memory_region((b)->p + (b)->n + 1, (b)->cap - (b)->n - 1)
#else
#define OPEN(b) (void)0
#define SHUT(b) (void)0
#endif
void put(struct buf *b, const void *d, size_t n)
{
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = (b->n + n + 1) * 2; char *p = realloc(b->p, c);
        if (!p) { b->bad = 1; return; }
        b->p = p; b->cap = c;
    }
    OPEN(b);
    if (n) memcpy(b->p + b->n, d, n);       /* (nothing may come as NULL, which memcpy must not get) */
    b->n += n; b->p[b->n] = 0; SHUT(b);
}
void puts_(struct buf *b, const char *s) { put(b, s, strlen(s)); }
/* the byte written at S as itself, \/ or \u002f, and how long that is */
static int written(const char *s, size_t n, size_t *len)
{
    char h[5] = ""; *len = 1;
    if (*s != '\\' || n < 2) return (unsigned char)*s;
    if (s[1] != 'u') { *len = 2; return (unsigned char)s[1]; }
    if (n < 6) return '\\';
    memcpy(h, s + 2, 4); *len = 6;
    return (int)strtol(h, NULL, 16);
}
void mask_key(char *s, size_t n, const char *key)
{
    size_t kl = strlen(key), least = kl < 12 ? kl : 12, len;
    if (kl < 6) return;
    for (size_t i = 0; i < n; i++) {
        size_t e = i, k = 0;
        if (s[i] != key[0] && s[i] != '\\') continue;
        while (k < kl && e < n) {
            if (s[e] == key[k]) len = 1;
            else if (written(s + e, n - e, &len) != (unsigned char)key[k]) break;
            e += len; k++;
        }
        if (k >= least) { memset(s + i, '*', e - i); i = e - 1; }
    }
}
void put_json(struct buf *b, const char *s)
{
    size_t cap = strlen(s) * 6 + 3; char *t = malloc(cap);
    if (!t || json_esc(t, cap, s) < 0) b->bad = 1; else puts_(b, t);
    free(t);
}
void putf(struct buf *b, const char *fmt, ...)
{
    char t[500]; va_list a;
    va_start(a, fmt); vsnprintf(t, sizeof t, fmt, a); va_end(a);
    puts_(b, t);
}
void buf_free(struct buf *b) { free(b->p); memset(b, 0, sizeof *b); }
int buf_data(void *arg, const void *d, size_t n) { struct buf *b = arg; if (b->n + n > 1 << 20) return 1; put(b, d, n); return b->bad; }
void text_of(const struct json *j, int t, char *out, size_t cap)
{
    json_str(j, t, out, cap);
    for (char *c = out; *c; c++) if ((unsigned char)*c < 0x20) *c = ' ';
}

/* OBJ's KEY, or DEF where it has none */
const char *field_str(const struct json *j, int obj, const char *key, const char *def, char *out, size_t cap)
{
    if (obj < 0 || !json_str(j, json_get(j, obj, key), out, cap) || !out[0]) snprintf(out, cap, "%s", def);
    return out;
}

void put_pair(struct buf *b, const char *key, const char *v) { puts_(b, ",\""); puts_(b, key); puts_(b, "\":"); put_json(b, v); }
void hex_of(char *out, const void *d, size_t n) { for (size_t i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02x", ((const unsigned char *)d)[i]); }
void put_error(struct buf *b, const char *why) { puts_(b, "{\"error\":"); put_json(b, why); puts_(b, "}"); }
void put_into(struct buf *b, const char *member)
{
    if (b->bad || b->n < 2 || b->p[b->n - 1] != '}') return;
    b->n--; puts_(b, b->p[b->n - 1] == '{' ? "" : ","); puts_(b, member); puts_(b, "}");
}
#define AS_ASKED "\"as_asked\":true"
void put_as_asked(struct buf *b) { put_into(b, AS_ASKED); }
void drop_as_asked(struct buf *b)
{
    const size_t l = sizeof "," AS_ASKED "}" - 1;
    if (!b->bad && b->n > l && !memcmp(b->p + b->n - l, "," AS_ASKED "}", l)) { b->n -= l; puts_(b, "}"); }
}
