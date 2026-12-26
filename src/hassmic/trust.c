/* See trust.h.  state/trusted-certs has a line for each that is trusted, "<at> <fingerprint>"; what was refused is known until the next start only */
#include "trust.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "net.h"
#include "statefile.h"

#define MOST 24
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;        /* a leaf */
static struct trust t[MOST]; static int n, loaded;

static void state_path(char *out, size_t cap) { const char *d = getenv("HASSMIC_STATE"); snprintf(out, cap, "%s/trusted-certs", d ? d : "/data/local/hassmic/state"); }
static int is_print(const char *s) { return strlen(s) == TRUST_PRINT - 1 && strspn(s, "0123456789abcdef") == TRUST_PRINT - 1; }
/* AT as trust_at writes it, of a server at home */
static int is_at(const char *at)
{
    char host[TRUST_AT], back[TRUST_AT]; const char *colon = strrchr(at, ':'); int v6 = at[0] == '['; size_t l = colon ? (size_t)(colon - at) : 0;
    if (!l || l >= sizeof host || (v6 && (l < 3 || at[l - 1] != ']'))) return 0;
    snprintf(host, sizeof host, "%.*s", (int)l - 2 * v6, at + v6);
    return !trust_at(host, atoi(colon + 1), back) && !strcmp(back, at) && net_home_name(host);
}
static int find(const char *at) { int i = 0; while (i < n && strcmp(t[i].at, at)) i++; return i; }
static void take_out(int i) { memmove(t + i, t + i + 1, (size_t)(--n - i) * sizeof *t); }
static void load(void)                      /* lock held, as for all below */
{
    char p[300], line[TRUST_AT + TRUST_PRINT + 4], *print; FILE *f; state_path(p, sizeof p);
    if (loaded++ || !(f = fopen(p, "r"))) { loaded = 1; return; }
    while (n < MOST && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        if (!(print = strchr(line, ' '))) continue;
        *print++ = 0;
        if (!is_at(line) || !is_print(print) || find(line) < n) continue;
        memset(&t[n], 0, sizeof *t); memcpy(t[n].at, line, strlen(line) + 1); memcpy(t[n++].pin, print, TRUST_PRINT);
    }
    fclose(f);
}
static int keep(void)
{
    char p[300], b[MOST * (TRUST_AT + TRUST_PRINT + 1)]; size_t l = 0; state_path(p, sizeof p);
    for (int i = 0; i < n; i++) if (t[i].pin[0]) l += (size_t)snprintf(b + l, sizeof b - l, "%s %s\n", t[i].at, t[i].pin);
    return statefile_write(p, 0600, b, l);
}
/* AT's place, a new one where it has none: in turn the oldest goes that nobody trusts.  -1: all are trusted */
static int place(const char *at)
{
    int i = find(at), old = 0;
    if (i < n) return i;
    if (n == MOST) { while (old < n && t[old].pin[0]) old++; if (old == n) return -1; take_out(old); }
    memset(&t[n], 0, sizeof *t); snprintf(t[n].at, sizeof t->at, "%s", at);
    return n++;
}
/* PRINT, "" none, is AT's (at I) from now on, on the flash too, or all stays as it was */
static const char *pin_it(int i, const char *print)
{
    char was[TRUST_PRINT]; memcpy(was, t[i].pin, sizeof was);
    snprintf(t[i].pin, sizeof t->pin, "%s", print);
    int rc = keep(); if (rc) memcpy(t[i].pin, was, sizeof was);
    if (!t[i].pin[0] && !t[i].now[0]) take_out(i);
    return rc ? "it could not be saved" : NULL;
}

int trust_at(const char *host, int port, char at[TRUST_AT])
{
    struct in6_addr a; char v6[INET6_ADDRSTRLEN]; int is6 = inet_pton(AF_INET6, host, &a) == 1;
    if (is6) host = inet_ntop(AF_INET6, &a, v6, sizeof v6);
    if (port < 1 || port > 65535 || strpbrk(host, " \n") || snprintf(at, TRUST_AT, is6 ? "[%s]:%d" : "%s:%d", host, port) >= TRUST_AT) return -1;
    for (char *c = at; *c; c++) *c = (char)tolower((unsigned char)*c);
    return 0;
}
int trust_pin(const char *at, char pin[TRUST_PRINT])
{
    pthread_mutex_lock(&lock); load(); int i = find(at); memcpy(pin, i < n ? t[i].pin : "", i < n ? TRUST_PRINT : 1); pthread_mutex_unlock(&lock);
    return pin[0] != 0;
}
void trust_saw(const struct trust *s)
{
    pthread_mutex_lock(&lock); load();
    int i = s->now[0] ? place(s->at) : find(s->at);
    if (i >= 0 && i < n) { struct trust x = *s; memcpy(x.pin, t[i].pin, sizeof x.pin); t[i] = x; if (!x.pin[0] && !x.now[0]) take_out(i); }
    pthread_mutex_unlock(&lock);
}

int trust_get(int i, struct trust *out)
{
    pthread_mutex_lock(&lock); load(); int is = i < n; if (is) *out = t[i]; pthread_mutex_unlock(&lock);
    return is;
}
const char *trust_add(const char *at, const char *print)
{
    const char *why;
    pthread_mutex_lock(&lock); load(); int i = find(at);
    if (i == n || !t[i].now[0] || strcmp(t[i].now, print)) why = "it shows another certificate now, or none: test it and look again";
    else if (!(why = pin_it(i, print))) t[i].now[0] = 0;
    pthread_mutex_unlock(&lock);
    return why;
}
const char *trust_drop(const char *at)
{
    pthread_mutex_lock(&lock); load(); int i = find(at);
    const char *why = i == n || !t[i].pin[0] ? "it is gone already" : pin_it(i, "");
    pthread_mutex_unlock(&lock);
    return why;
}
const char *trust_take(const char *at, const char *print)
{
    if (!is_at(at) || !is_print(print)) return "not understood";
    pthread_mutex_lock(&lock); load(); int i = place(at);
    const char *why = i < 0 ? "no more fit" : pin_it(i, print);
    if (!why) t[i].now[0] = 0;              /* (what it was refused for may be this one: the next connection tells) */
    pthread_mutex_unlock(&lock);
    return why;
}
