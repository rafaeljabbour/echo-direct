/* Text that grows, for direct mode's requests.  bad: memory ran out, the text is not whole */
#ifndef DIRECT_BUF_H
#define DIRECT_BUF_H
#include <stddef.h>
struct json;
struct buf { char *p; size_t n, cap; int bad; };
void put(struct buf *b, const void *d, size_t n);
void puts_(struct buf *b, const char *s);
void put_pair(struct buf *b, const char *key, const char *v);     /* ,"KEY":"V" */
void put_json(struct buf *b, const char *s);        /* as a JSON string, quotes included */
void hex_of(char *out, const void *d, size_t n);     /* the N bytes at D in hex: 2 N characters and their end */
void put_error(struct buf *b, const char *why);       /* {"error":"WHY"}, as a tool answers that could not do it */
void put_into(struct buf *b, const char *member);      /* MEMBER, "KEY":VALUE, as the last one of the JSON object that B ends with */
/* The object that B ends with is what a tool tells: it did just what it was asked, and nothing it tells is news to whoever knows what was asked.  The one sign for
 * that, in what it tells and so also when another Echo did it; what it is for: direct_tools.h tools_answer */
void put_as_asked(struct buf *b);
void drop_as_asked(struct buf *b);          /* (nobody had an answer that waits for it) */
void putf(struct buf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));      /* at most 500 bytes */
void buf_free(struct buf *b);
int  buf_data(void *arg, const void *d, size_t n);      /* http.h's `data`, into the buf ARG: a megabyte at most */
/* the most of the first N bytes of S that ends between two characters (UTF-8) */
static inline size_t whole_chars(const char *s, size_t n) { while (n && ((unsigned char)s[n] & 0xc0) == 0x80) n--; return n; }
/* Wherever a service's own words come in, before they are shown, logged or sent on: KEY in the N bytes at S (JSON or plain)
 * becomes ****, also when only its beginning is there.  A key shorter than 6 is left: it could be any word */
void mask_key(char *s, size_t n, const char *key);
void text_of(const struct json *j, int t, char *out, size_t cap);      /* the string T of J as it is kept: on one line */
const char *field_str(const struct json *j, int obj, const char *key, const char *def, char *out, size_t cap);     /* OBJ's KEY in J, or DEF where it has none or "" */
#endif
