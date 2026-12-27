/* Where direct mode's files keep what the Echo knows: one place.  Here and not in a .c, so that a file's test needs no other file for it */
#ifndef DIRECT_STATE_H
#define DIRECT_STATE_H
#include <stdio.h>
#include <stdlib.h>
/* FILE in the folder of what the Echo keeps.  HASSMIC_STATE: another folder (tests) */
static inline void state_path(char *out, size_t cap, const char *file) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/%s", d ? d : "/data/local/hassmic/state", file); }
#endif
