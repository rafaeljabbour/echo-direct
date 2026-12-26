/* Names as people say them, compared with names as directories write them.  See direct_match.h */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "direct_match.h"

void fold(const char *in, char *out, size_t cap)
{
    static const char plain[] = "aaaaaaaceeeeiiiidnooooo ouuuuypsaaaaaaaceeeeiiiidnooooo ouuuuypy";      /* U+00C0..U+00FF */
    static const char *const num[] = { "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten" };
    char t[200]; size_t n = 0, o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && n + 10 < sizeof t; p++) {
        if (isalnum(*p)) t[n++] = (char)tolower(*p);
        else if (*p == 0xc3 && p[1] >= 0x80 && p[1] <= 0xbf) t[n++] = plain[*++p - 0x80];
        else if (*p == 0xe2 && p[1] == 0x80 && (p[2] == 0x98 || p[2] == 0x99)) p += 2;       /* the apostrophe as print has it */
        else if (*p >= 0x80) t[n++] = (char)*p;                             /* (other scripts: compared as they are) */
        else if (*p == '\'') continue;
        else if (*p == '%') n += (size_t)snprintf(t + n, sizeof t - n, " percent ");
        else if (n && t[n - 1] != ' ') t[n++] = ' ';
    }
    while (n && t[n - 1] == ' ') n--;
    t[n] = 0; out[0] = 0;
    char *save_, *w = strtok_r(t, " ", &save_);
    for (; w; w = strtok_r(NULL, " ", &save_)) {
        char d[12]; for (int i = 0; i < 11; i++) if (!strcmp(w, num[i])) { snprintf(d, sizeof d, "%d", i); w = d; break; }
        int k = snprintf(out + o, cap - o, "%s%s", o ? " " : "", w);
        if (k < 0 || (size_t)k >= cap - o) { out[o] = 0; break; }
        o += (size_t)k;
    }
}
void squeeze(char *s) { char *o = s; for (; *s; s++) if (*s != ' ') *o++ = *s; *o = 0; }

void said_of(struct said *w, const char *words, const char *const *fillers)
{
    char t[100], *s_, *p;
    memset(w, 0, sizeof *w); fold(words, w->q, sizeof w->q); snprintf(w->tight, sizeof w->tight, "%s", w->q); squeeze(w->tight);
    for (int all = 0; all < 2 && !w->n; all++) {        /* (only fillers: "The Station" is a name as well) */
        snprintf(t, sizeof t, "%s", w->q);
        for (p = strtok_r(t, " ", &s_); p && w->n < 8; p = strtok_r(NULL, " ", &s_)) if (all || !filler(p, fillers)) snprintf(w->word[w->n++], sizeof *w->word, "%s", p);
    }
}
int filler(const char *w, const char *const *fillers) { for (; *fillers; fillers++) if (!strcmp(w, *fillers)) return 1; return 0; }
int has_word(const char *spaced, const char *tight, const char *w)
{
    char a[260], b[40]; if (strlen(w) > 2 && strstr(tight, w)) return 1;
    snprintf(a, sizeof a, " %s ", spaced); snprintf(b, sizeof b, " %s ", w);
    return strstr(a, b) != NULL;
}
void url_word(struct buf *b, const char *s) { for (; *s; s++) if (isalnum((unsigned char)*s)) put(b, s, 1); else putf(b, "%%%02X", (unsigned char)*s); }
