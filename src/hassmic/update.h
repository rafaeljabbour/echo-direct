/* Online updates: the project's releases on GitHub, installed through root's installer like a push (update.c). */
#ifndef UPDATE_H
#define UPDATE_H

#include <stddef.h>

enum { UPDATE_OFF, UPDATE_BETA, UPDATE_RELEASE };
extern const char *const update_channels[3];    /* "off", "beta", "release": the select's options and the settings file */

struct update_state {
    int in_progress;                /* downloading or installing */
    float progress;                 /* percent of the download, while in_progress */
    char current[64];               /* what runs: VERSION (commit time, UTC) if CI published it, else VERSION+BUILD */
    char latest[64];                /* newest on the channel; = current while off or not looked yet */
    char summary[256];              /* release notes (cut short), or why the last look or install failed */
    int failed;                     /* ...it is the latter */
    char url[192];                  /* the release's page */
};

/* thread; changed(): update_get() changed, called without locks.  USUAL: the channel while nobody chose one; it looks every EVERY_S */
void update_start(void (*changed)(void), int usual, int every_s);
int  update_channel(int ch);                /* UPDATE_*, or -1 to read; a new channel is looked at at once */
int  update_chosen(void);                   /* somebody chose the channel, "off" too: only then it is saved */
const char *update_source(void);            /* https://.../<this build's commit>: its files, without a slash at the end; "" unknown */
void update_check(void);                    /* look now */
void update_install(void);                  /* download and install the newest on the channel, if it is newer than what runs */
void update_get(struct update_state *s);
int  update_newer(const struct update_state *s);  /* LATEST is newer than what runs, not only another one (after a beta, the last release) */
int  update_probe(char *err, size_t cap);         /* reaches GitHub? 0, or -1 with why; blocks up to 15 s, no locks held */
/* One GET through the same client (http.c) and sockets, for plugin_fetch.c (the plugin index, another Echo's revocation
 * list): update.c says how; "hassmic" as its User-Agent, no version; redirects to HTTPS only.  SECS: all the time it
 * has.  0, or -1 and why */
int  update_fetch(const char *url, size_t max, long secs, const volatile int *stop, unsigned char **data, size_t *len, char *err, size_t cap);
/* The same from another Echo of the network (plugin_fetch.c's member fetch): plain HTTP only, HDRS (NULL-ended,
 * "Name: value") sent with it, no redirect followed and any answer but 200 an error */
int  update_fetch_lan(const char *url, const char *const *hdrs, size_t max, long secs, unsigned char **data, size_t *len, char *err, size_t cap);
#endif
