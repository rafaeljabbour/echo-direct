/* Where direct mode's files keep what the Echo knows, and how one is read whole: one place.  Here and not in a .c, so that a file's test needs no other file for it */
#ifndef DIRECT_STATE_H
#define DIRECT_STATE_H
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
/* FILE in the folder of what the Echo keeps.  HASSMIC_STATE: another folder (tests) */
static inline void state_path(char *out, size_t cap, const char *file) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", file); }
#define STATE_MOST (256 * 1024)             /* bytes: more than any of them is written with (40 plans, each with a text and a station) */
/* All of FILE, N bytes and a NUL after them, to be freed.  NULL, and errno: there is none, it is larger than STATE_MOST, or it cannot be read to its end */
static inline char *state_read(const char *file, size_t *n)
{
    char p[300], *t = NULL; long all; state_path(p, sizeof p, file); FILE *f = fopen(p, "rb"); *n = 0;
    if (!f) return NULL;
    errno = EFBIG;                          /* (unless something below says another) */
    if (!fseek(f, 0, SEEK_END) && (all = ftell(f)) >= 0 && all <= STATE_MOST && !fseek(f, 0, SEEK_SET) && (t = malloc((size_t)all + 1))) {
        if (fread(t, 1, (size_t)all, f) == (size_t)all) t[*n = (size_t)all] = 0; else { free(t); t = NULL; }
    }
    fclose(f);
    return t;
}
#endif
