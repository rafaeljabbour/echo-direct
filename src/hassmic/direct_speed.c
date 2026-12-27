#include "direct_speed.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct_conf.h"
#include "direct_stretch.h"
#include "statefile.h"

static const int steps[] = { STRETCH_MIN, 60, 70, 85, 100, 115, 130, 150, 175, 200, STRETCH_MAX };        /* each is heard as another speed than the one before it */
enum { STEPS = sizeof steps / sizeof *steps };
static atomic_int now;                      /* 0: not read yet */

static int there_is(int percent) { return percent >= STRETCH_MIN && percent <= STRETCH_MAX; }
int speed_now(void)
{
    int v = atomic_load(&now), none = 0;
    if (v) return v;
    char p[300]; state_path(p, sizeof p, "speed"); FILE *f = fopen(p, "r");
    if (!f || fscanf(f, "%d", &v) != 1 || !there_is(v)) v = 100;
    if (f) fclose(f);
    return atomic_compare_exchange_strong(&now, &none, v) ? v : none;       /* (else it was set meanwhile) */
}
int speed_set(int percent)
{
    char p[300], v[16];
    if (!there_is(percent)) return -1;
    state_path(p, sizeof p, "speed"); snprintf(v, sizeof v, "%d\n", percent);
    if (statefile_write(p, 0644, v, strlen(v))) return -1;
    atomic_store(&now, percent);
    return 0;
}
void speed_put(struct buf *b)
{
    putf(b, ",\"speed\":%d,\"speeds\":", speed_now());
    for (int i = 0; i < STEPS; i++) putf(b, i ? ",%d" : "[%d", steps[i]);
    puts_(b, "]");
}
void speed_tool(struct tool_call *c)
{
    const struct json *const j = c->j; const int a = c->a; struct buf *const b = c->b; char how[12]; const int was = speed_now(); int v = 100; json_str(j, json_get(j, a, "how"), how, sizeof how);
    if (!strcmp(how, "slower")) { v = STRETCH_MIN; for (int i = 0; i < STEPS; i++) if (steps[i] < was) v = steps[i]; }
    else if (!strcmp(how, "faster")) { v = STRETCH_MAX; for (int i = STEPS; i--; ) if (steps[i] > was) v = steps[i]; }
    else if (!strcmp(how, "to")) { const long long p = json_int(j, json_get(j, a, "percent"), 0); v = p > 0 && p <= STRETCH_MAX ? (int)p : 0; }
    else if (strcmp(how, "normal")) v = 0;
    if (!there_is(v)) putf(b, "{\"error\":\"how is slower, faster, normal, or to with percent %d to %d\"}", STRETCH_MIN, STRETCH_MAX);
    else if (v != was && speed_set(v)) puts_(b, "{\"error\":\"it could not be saved\"}");
    else { putf(b, v == was && v != 100 ? "{\"speed_percent\":%d,\"note\":\"it was that already\"}" : "{\"speed_percent\":%d}", v); if (v != was || v == 100) put_as_asked(b); }
}

static int into(void *arg, const int16_t *pcm, size_t frames) { struct buf *b = arg; put(b, pcm, frames * 2); return b->bad; }
void speed_voice(struct buf *pcm, int rate)
{
    struct buf b = { 0 }; struct stretch *s = speed_now() == 100 ? NULL : malloc(sizeof *s);
    if (!s) return;
    stretch_begin(s, rate, 1);
    if (stretch_put(s, (const int16_t *)(const void *)pcm->p, pcm->n / 2, speed_now(), into, &b) || stretch_end(s, into, &b)) buf_free(&b);
    else { buf_free(pcm); *pcm = b; }
    free(s);
}
