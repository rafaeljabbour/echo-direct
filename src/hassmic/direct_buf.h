/* Text that grows, for direct mode's requests.  bad: memory ran out, the text is not whole */
#ifndef DIRECT_BUF_H
#define DIRECT_BUF_H
#include <stddef.h>
struct buf { char *p; size_t n, cap; int bad; };
void put(struct buf *b, const void *d, size_t n);
void puts_(struct buf *b, const char *s);
void put_json(struct buf *b, const char *s);        /* as a JSON string, quotes included */
void putf(struct buf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));      /* at most 500 bytes */
void buf_free(struct buf *b);
#endif
