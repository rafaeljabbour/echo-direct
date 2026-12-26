/* The servers of trust.h for the settings page and for the user's other Echos (direct_trust.c) */
#ifndef DIRECT_TRUST_H
#define DIRECT_TRUST_H
#include "direct_buf.h"
#include "json.h"
void certs_put(struct buf *b);              /* [{at, pin, now, names, until, known, good}], as struct trust has them */
void certs_page(const char *text, char *err, size_t cap);       /* "trust <at> <fingerprint>" or "untrust <at>"; ERR stays "" when it is done */
void certs_give(struct buf *b);             /* [{at, pin}], the trusted ones, for another Echo of the user's */
void certs_take(const struct json *j, int list);        /* that of another Echo: each is added, or takes the place of what is trusted there now */
#endif
