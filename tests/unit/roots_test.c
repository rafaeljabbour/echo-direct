/* The roots built into tls.c against what these servers showed on 2026-12-26 (testdata/roots), on that day and after
 * 2028-01-28, when the old root ends that Android 9's list knows Google's by.  Run as: roots_test HOST.pem...  tls.c is
 * included with a folder of its own as the Echo's: build/roots-echo, with Android 9's list in it. */
#include "../../src/hassmic/tls.c"

#define DAY 1798329600                  /* 2026-12-27 */
#define LATER 1835481600                /* 2028-03-01 */
static time_t now;
time_t __wrap_time(time_t *t);
time_t __wrap_time(time_t *t) { if (t) *t = now; return now; }

static int failed;
static void check(int good, const char *host, const char *what) { if (!good) failed = 1; printf("%s %s: %s\n", good ? "ok  " : "FAIL", host, what); }

static uint32_t flags(mbedtls_x509_crt *chain, mbedtls_x509_crt *roots, const char *host, time_t at)
{
    uint32_t f = 0; now = at;
    int rc = mbedtls_x509_crt_verify(chain, roots, NULL, host, &f, NULL, NULL);
    return rc && !f ? ~0u : f;
}

int main(int argc, char **argv)
{
    static mbedtls_x509_crt old; size_t n = 0, bytes = 0; int google = 0, dropped = 0;
    psa_crypto_init();
    mbedtls_x509_crt *ours = ca_chain(0), *home = ca_chain(1);
    if (!ours || mbedtls_x509_crt_parse_file(&old, CA_FOLDER "/android9.pem")) { puts("FAIL no roots"); return 1; }
    for (mbedtls_x509_crt *c = ours; c; c = c->next) { n++; bytes += c->raw.len; }
    check(n > 100 && bytes == ca_roots_len, "built in", "every root is read");
    for (int i = 1; i < argc; i++) {
        mbedtls_x509_crt c, *last = &c; char host[100], end[300]; mbedtls_x509_crt_init(&c);
        const char *b = strrchr(argv[i], '/') + 1; snprintf(host, sizeof host, "%.*s", (int)strlen(b) - 4, b);
        if (mbedtls_x509_crt_parse_file(&c, argv[i]) || !c.next || !c.next->next) { check(0, host, "its certificates"); continue; }
        check(!flags(&c, &old, host, DAY), host, "valid today with Android 9's list");
        check(!flags(&c, ours, host, DAY) && !flags(&c, home, host, DAY), host, "valid today with ours, alone and beside the Echo's");
        check(flags(&c, ours, "elsewhere.example", DAY) == MBEDTLS_X509_BADCERT_CN_MISMATCH, host, "not for another name");
        /* later its own certificate has run out, whatever the root: from the one that signed it on */
        check(!flags(c.next, ours, NULL, LATER) && !flags(c.next, home, NULL, LATER), host, "valid in 2028 with ours");
        while (last->next->next) last = last->next;
        mbedtls_x509_dn_gets(end, sizeof end, &last->next->issuer);
        if (strstr(end, "CN=GlobalSign Root CA")) {
            google++;
            check(flags(c.next, &old, NULL, LATER) != 0, host, "refused in 2028 with Android 9's list");
            mbedtls_x509_crt_free(last->next); free(last->next); last->next = NULL;      /* the old link is no longer sent */
            check(flags(&c, &old, host, DAY) & MBEDTLS_X509_BADCERT_NOT_TRUSTED, host, "without the old link: refused with Android 9's list");
            check(!flags(&c, ours, host, DAY) && !flags(&c, home, host, DAY), host, "without the old link: valid with ours");
        }
        mbedtls_x509_crt_free(&c);
    }
    check(google == 5, "five of them", "end at Google's roots");
    /* a root that Mozilla dropped counts at home, where the owner's own would be, and nowhere else */
    for (mbedtls_x509_crt *r = &old; r; r = r->next) {
        char who[300]; mbedtls_x509_dn_gets(who, sizeof who, &r->subject);
        if (!strstr(who, "CN=TrustCor ")) continue;
        mbedtls_x509_crt *next = r->next; r->next = NULL; dropped++;
        check(flags(r, ours, NULL, DAY) & MBEDTLS_X509_BADCERT_NOT_TRUSTED && !flags(r, home, NULL, DAY), who, "only for a server at home");
        r->next = next;
    }
    check(dropped == 3, "TrustCor", "three of its roots are on Android 9's list");
    puts(failed ? "roots: FAILED" : "roots: ok");
    return failed;
}
