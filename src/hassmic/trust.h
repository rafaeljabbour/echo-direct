/* Servers at home that show a certificate no authority vouches for, mostly one they made themselves: what tls.c saw of them, and
 * which certificate somebody trusted for which server, on the settings page (direct_trust.c).
 *
 * Only a server at home is taken up here: by its name or address (net_home_name) and by where the connection went.  For all others there is
 * nothing to press: a public service has a certificate that checks out, and one that does not is a fault or somebody in between.
 * A trusted certificate takes the place of the usual check for that server and port: that one alone, whatever name or date is in it.  Any other
 * is refused there until somebody trusts it, or takes the trust back.
 * The certificate and not its key: its fingerprint is what a browser and openssl show, so it can be compared */
#ifndef TRUST_H
#define TRUST_H

#define TRUST_AT 272
#define TRUST_PRINT 65                      /* SHA-256 of a certificate, in hex digits */
struct trust {
    char at[TRUST_AT];                      /* "nas.local:8443", "[fd00::1]:443", as a browser writes it */
    char pin[TRUST_PRINT];                  /* the one that is trusted, "" none */
    char now[TRUST_PRINT];                  /* the one it showed last, where that was refused, "" otherwise.  Of it: */
    char names[200], until[11];             /* whom it is for, its last day */
    int known, good;                        /* an authority vouches for it; it passes the usual check too */
};

/* tls.c's.  AT of a server, -1: too long; its trusted certificate, 0: none; what came of a connection to a server at home, NOW "": all well */
int  trust_at(const char *host, int port, char at[TRUST_AT]);
int  trust_pin(const char *at, char pin[TRUST_PRINT]);
void trust_saw(const struct trust *t);

/* The settings page's.  Each says why it could not be done, or NULL */
int  trust_get(int i, struct trust *t);     /* the I-th, 0: there are no more */
const char *trust_add(const char *at, const char *print);       /* only what was refused there last: PRINT is what somebody looked at */
const char *trust_drop(const char *at);
const char *trust_take(const char *at, const char *print);      /* as another Echo of the user's has it */
#endif
