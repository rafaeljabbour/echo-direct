/* Minimal RFC 6455 WebSocket endpoint: accept an upgrade on a connected socket, or connect out.  Blocking I/O.
 * One reader thread; ws_send may be called from several threads (serialised internally). */
#ifndef WS_H
#define WS_H
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

enum { WS_TEXT = 1, WS_BINARY = 2, WS_CLOSE = 8, WS_PING = 9, WS_PONG = 10 };

struct tls;
struct ws { int fd, client; uint8_t *buf; size_t cap; pthread_mutex_t wlock; struct tls *tls; int rcv_ms;
            int code; char why[124]; };          /* what the far end closed with (RFC 6455 7.4), 0 and "" while it did not say */

int  ws_accept(struct ws *w, int fd, char *path, size_t pathsz);           /* server side; path of the GET, may be NULL */
int  ws_connect(struct ws *w, const char *host, int port, const char *path);
/* the same over TLS (wss://; tls.c): VERIFY checks the server's certificate; ERR (may be NULL) says why it failed */
int  ws_connect_tls(struct ws *w, const char *host, int port, const char *path, int verify, char *err, size_t cap);
/* the same, to a service of the internet that wants more than an address.  HEADERS: "Name: value" lines, NULL at the end
 * (from saferayar's Gemini Live client, echo-dot-assist#439).  The certificate is always checked.  STOP (may be NULL),
 * set by another thread, ends it, though not the lookup and the TCP connection (5 s an address).  -1 with the reason in
 * ERR; where the server answered with something else than an upgrade, *STATUS is its HTTP status (else 0) and ERR the
 * start of its body */
struct ws_dial { const char *host, *path, *const *headers; int port, tls; const volatile int *stop; const int *fd; struct tls *t; };     /* FD: a connection that stands (T: its TLS) and is ws_dial's from then on, NULL: it makes one */
int  ws_dial(struct ws *w, const struct ws_dial *d, int *status, char *err, size_t cap);
/* the receive timeout of a client's connection: silence this long ends ws_recv (0) */
void ws_timeout(struct ws *w, int secs);
int  ws_send(struct ws *w, int opcode, const void *data, size_t len);
/* 1 = complete message (fragments joined, NUL appended, *data valid until the next call), 2 = one beyond 4 MB, read
 * and dropped (*data: its first 256 bytes), 0 = closed, -1 = error.
 * Ping is answered, close is echoed. */
int  ws_recv(struct ws *w, int *opcode, uint8_t **data, size_t *len);
void ws_close(struct ws *w);
/* The connection ends now, for its reader and its writers, which find out by themselves; ws_close still has to come */
void ws_hang_up(struct ws *w);
void ws_random(void *out, size_t len);
#endif
