/* hassmic's HTTP/1.1 client over its own TLS (tls.c; issue #236), in place of the firmware's libcurl: online updates
 * and the plugin index (update.c, plugin_fetch.c), media over HTTPS (https.c), Amazon's downloads (davs.c), Music
 * Assistant's images over https:// (mass.c).  One request per connection (Connection: close), unless the caller keeps
 * it (LINE); redirects followed as the caller says, bodies by length, chunks or the connection's end. */
#ifndef HTTP_H
#define HTTP_H
#include <stddef.h>

/* The longest address taken, its NUL included: http.c's, https.c's and every media address Home Assistant sends
 * (proto_esphome.c; issue #375: 1024 cut signed and stream URLs of 1100 to 1600 bytes, and the cut one was fetched).
 * Servers refuse a longer request line anyway: aiohttp's (Home Assistant's) at 8190 bytes, nginx's at 8 kB */
#define HTTP_URL_MAX 8192

struct http {
    /* the request */
    const char *url;                    /* http:// or https:// (no user or password in it) */
    const char *method;                 /* NULL: GET, or POST where there is a body */
    const char *const *headers;         /* NULL or NULL-ended "Name: value" lines, sent as given */
    const void *body; size_t body_len;  /* a POST's (Content-Length added) */
    const char *agent;                  /* User-Agent; NULL: none sent */
    int redirects;                      /* how many to follow (0: a 3xx is the answer) */
    int redirect_https;                 /* 1: a redirect only to https:// (else it fails); 0: http:// too */
    int plain;                          /* 1: http:// only, no TLS (another Echo's settings port) */
    int lan;                            /* 1: a plain socket(), which the egress lock keeps on the local network; 0:
                                           net_socket (any address) */
    int verify;                         /* 1: the certificate checked (tls.c) */
    int away;                           /* 1: no address in the home network, a redirect's neither (an address strangers gave: a radio station's);
                                           2: none once a server outside it was reached (an address the user gave, which may be at home: its redirects) */
    /* A connection from an earlier request or from http_dial, NULL inside: none; used when it goes to URL's server and still stands.  Afterwards the one the answer
     * came over, when it can carry another request, else NULL inside.  A server may close a kept one at any moment, also as the request goes out: when
     * it ends without a byte of an answer, the request goes out once more over a new one.  So only for what may be asked twice */
    struct http_line **line;
    /* 1: somebody waits for it, and it may be asked twice.  A connection that is slow to stand gets company, and so does one over which the request does
     * not get through (packets lost, a router that forgot it): the first that stands is used, and the request goes again over that one only when
     * the server's side has not acknowledged all of it.  Never because the server thinks */
    int race;
    int icy;                            /* 1: "ICY 200 OK" is an answer too (old Shoutcast servers) */
    /* times (s; 0: none, but CONNECT_S 0 is 30 s): CONNECT_S for each address's connection and TLS handshake, TOTAL_S for all of it from the
     * name lookup on, and the transfer fails when fewer than LOW_BYTES came in any LOW_S (libcurl's low speed limit:
     * LOW_BYTES 1 = nothing in LOW_S; a moving window, LOW_S at most 64) */
    int connect_s, total_s, low_s; long low_bytes;
    const volatile int *stop;           /* set by another thread: ends it within 250 ms (but a name lookup: getaddrinfo) */
    /* the answer: HEAD with the final response's status (not a redirect's) and Content-Length (-1: not given),
     * before any of its body; BODY with each piece.  Either returns nonzero to end it there (http_run: HTTP_ENDED) */
    int (*head)(void *arg, int status, long long length);
    int (*data)(void *arg, const void *d, size_t n);
    void (*field)(void *arg, const char *name, const char *value);      /* may be NULL: every header line; NAME "" before an answer's first (a redirect's too) */
    void *arg;
    /* out */
    char *from; size_t from_cap;        /* may be NULL: the address the final answer came from, after redirects */
    int status;                         /* the final response's (0 if none came) */
    struct { int kept, company, again;  /* it went over a connection from before; more were opened beside a slow one; times it was sent anew */
             long connect_ms, first_ms; /* waited for a connection; from the beginning to the answer's head, 0: none came */
             long up_ms;                /* from the request's first byte until the server's side had acknowledged its last, 0: it never had */
             unsigned resent; long rtt_ms;      /* packets that went twice, and the round trip, as the kernel measured them (TCP_INFO) */
    } how;
    int sent;                           /* 1: a connection stood and the request began to go out, so the server may have acted
                                           on it, whatever came of it; 0: no server has seen anything of it */
};

enum { HTTP_OK = 0, HTTP_FAILED = -1, HTTP_ENDED = -2, HTTP_CANCELLED = -3 };

/* Runs R; HTTP_OK when the whole body came (whatever its status), HTTP_ENDED when a callback ended it, HTTP_CANCELLED
 * when STOP did, HTTP_FAILED with why in ERR.  Blocks; no lock held. */
int http_run(struct http *r, char *err, size_t cap);

/* Connects to R's server (its url, connect_s, total_s, stop, lan, away, verify, race and line) and asks nothing yet.  HTTP_OK with the connection in LINE, or as above */
int http_dial(struct http *r, char *err, size_t cap);
int http_line_to(const struct http_line *l, const char *url);       /* 1: it goes to URL's server */
struct tls;
int http_line_open(struct http_line *l, struct tls **t);     /* its socket (non-blocking) and TLS (NULL: none), the caller's from now on; L is gone */
void http_line_drop(struct http_line *l);                            /* closes it; NULL is fine */

/* REF as a document at BASE means it (a playlist's entry), into OUT: 0, or -1 (another scheme, too long, no address) */
int http_join(const char *base, const char *ref, char *out, size_t cap);

/* A certificate's refusal, for the words around it ("the settings page's ... off accepts it"): ERR as http_run left it */
int http_cert_refused(const char *err);
/* one of the times above (TOTAL_S, LOW_S) ran out, likewise */
int http_too_slow(const char *err);
#endif
