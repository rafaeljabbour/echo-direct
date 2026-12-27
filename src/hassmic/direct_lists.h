/* The home's lists in direct mode: shopping, to do, any other somebody names.  All paired Echos have the same (direct_shared.h) */
#ifndef DIRECT_LISTS_H
#define DIRECT_LISTS_H
#include "direct_call.h"
#include "direct_shared.h"
extern struct shared shared_lists;
tool_fn lists_tool;                         /* the tool "lists": {do, list, items}, and what the AI is told */
void lists_tell(struct buf *b);             /* which there are, for an AI's instructions; nothing where there are none */
int  lists_names(struct buf *b);            /* what they are called (direct_known.h) */
void lists_put(struct buf *b);              /* [{list, items: [], marks: []}], for the page: what each item is known by */
/* The page's request: as the tool, but {do: remove, marks} takes off just those.  ERR: "", or why not all of it was done */
void lists_page(const char *args, char *err, size_t cap);
#endif
