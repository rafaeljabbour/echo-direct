/* The home's lists in direct mode: shopping, to do, any other somebody names.  All paired Echos have the same (direct_shared.h) */
#ifndef DIRECT_LISTS_H
#define DIRECT_LISTS_H
#include "direct_shared.h"
extern struct shared shared_lists;
void lists_tool(const struct json *j, int a, struct buf *b);    /* the tool "lists": {do, list, items}, and what the AI is told */
void lists_tell(struct buf *b);             /* which there are, for an AI's instructions; nothing where there are none */
void lists_put(struct buf *b);              /* [{list, items: []}] */
#endif
