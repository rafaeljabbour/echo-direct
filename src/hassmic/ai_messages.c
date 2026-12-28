/* Claude's Messages API (docs: platform.claude.com) */
#include "ai.h"
#include <string.h>
#include "direct_wire.h"

static void body(struct buf *b, const struct ai_ask *a)
{
    puts_(b, "{\"model\":"); put_json(b, a->model);
    putf(b, ",\"max_tokens\":%d", a->most ? a->most : 4096);       /* (its thinking counts too) */
    if (a->along) puts_(b, ",\"stream\":true");
    if (!strcmp(a->effort, "none")) puts_(b, ",\"thinking\":{\"type\":\"disabled\"}");       /* (not a word of its scale; a model that always thinks refuses it, and is asked once more without) */
    else if (a->effort[0]) { puts_(b, ",\"output_config\":{\"effort\":"); put_json(b, a->effort); puts_(b, "}"); }
    puts_(b, ",\"system\":"); put_json(b, a->about);
    if (a->tools->n) { puts_(b, ",\"tools\":["); put(b, a->tools->p, a->tools->n); puts_(b, a->last ? "],\"tool_choice\":{\"type\":\"none\"}" : "]"); }      /* (it wants to see the tools it used) */
    puts_(b, ",\"messages\":["); put(b, a->talk->p, a->talk->n); puts_(b, "]}");
}

static void read_(const struct json *j, struct ai_said *s)
{
    int all = json_get(j, 0, "content"), uses = json_streq(j, json_get(j, 0, "stop_reason"), "tool_use");
    s->refused = json_streq(j, json_get(j, 0, "stop_reason"), "refusal"); s->ended = json_streq(j, json_get(j, 0, "stop_reason"), "end_turn");
    s->cut = json_streq(j, json_get(j, 0, "stop_reason"), "max_tokens") || json_streq(j, json_get(j, 0, "stop_reason"), "model_context_window_exceeded");
    static const char *const read[] = { "input_tokens", "cache_read_input_tokens", "cache_creation_input_tokens" };       /* (the first is without the others) */
    for (int i = 0; i < 3; i++) s->read += json_int(j, json_get(j, json_get(j, 0, "usage"), read[i]), 0);
    if (uses) { puts_(&s->own, "{\"role\":\"assistant\",\"content\":"); wire_raw(&s->own, j, all); puts_(&s->own, "}"); }
    JSON_EACH(j, all, k) {
        if (uses && json_streq(j, json_get(j, k, "type"), "tool_use")) ai_add(s, wire_string(j, json_get(j, k, "id")), wire_string(j, json_get(j, k, "name")), wire_text(j, json_get(j, k, "input")), NULL);
        else if (!uses && json_streq(j, json_get(j, k, "type"), "text")) ai_say(s, j, json_get(j, k, "text"));
    }
}

/* Its content comes block by block, and what a block holds piece by piece */
enum { OTHER, TEXT, THOUGHT, TOOL };
static int part(const struct json *j, struct ai_part *p)
{
    static const char *const grows[] = { "text", "thinking", "signature", "input" };        /* what is left to the pieces */
    char type[40]; int b = json_get(j, 0, "content_block"), d = json_get(j, 0, "delta"); struct json in = { 0 };
    json_str(j, json_get(j, 0, "type"), type, sizeof type);
    if (!strcmp(type, "content_block_start")) {
        p->kind = json_streq(j, json_get(j, b, "type"), "text") ? TEXT : json_streq(j, json_get(j, b, "type"), "thinking") ? THOUGHT : json_streq(j, json_get(j, b, "type"), "tool_use") ? TOOL : OTHER;
        p->words.n = p->sign.n = 0; puts_(&p->whole, p->whole.n ? "," : "{\"content\":[");
        if (p->kind == OTHER) { wire_raw(&p->whole, j, b); return -1; }
        puts_(&p->whole, "{");
        for (int k = json_first(j, b); k >= 0; k = json_next(j, b, json_next(j, b, k))) {
            char name[80]; int keep = 1; json_str(j, k, name, sizeof name);
            for (size_t i = 0; i < sizeof grows / sizeof *grows; i++) keep &= strcmp(name, grows[i]) != 0;
            if (keep) { ai_comma(&p->whole); wire_raw(&p->whole, j, k); puts_(&p->whole, ":"); wire_raw(&p->whole, j, json_next(j, b, k)); }
        }
        if (p->kind == TEXT) { ai_put(&p->words, j, json_get(j, b, "text")); ai_put(&p->text, j, json_get(j, b, "text")); }
    } else if (!strcmp(type, "content_block_delta")) {
        if (p->kind == TEXT) ai_put(&p->text, j, json_get(j, d, "text"));
        ai_put(&p->words, j, json_get(j, d, p->kind == TEXT ? "text" : p->kind == THOUGHT ? "thinking" : "partial_json")); ai_put(&p->sign, j, json_get(j, d, "signature"));
    } else if (!strcmp(type, "content_block_stop") && p->kind != OTHER) {
        const char *words = p->words.n ? p->words.p : "";
        puts_(&p->whole, p->kind == TEXT ? ",\"text\":" : p->kind == THOUGHT ? ",\"thinking\":" : ",\"input\":");
        if (p->kind != TOOL) put_json(&p->whole, words); else { puts_(&p->whole, words[0] && !json_parse(&in, words, p->words.n) ? words : "{}"); json_free(&in); }
        if (p->kind == THOUGHT) { puts_(&p->whole, ",\"signature\":"); put_json(&p->whole, p->sign.n ? p->sign.p : ""); }
        puts_(&p->whole, "}");
    } else if (!strcmp(type, "message_delta") && json_get(j, d, "stop_reason") >= 0) {
        if (!p->whole.n) puts_(&p->whole, "{\"content\":[");
        puts_(&p->whole, "],\"stop_reason\":"); wire_raw(&p->whole, j, json_get(j, d, "stop_reason")); puts_(&p->whole, "}"); p->done = 1; p->sure = json_streq(j, json_get(j, d, "stop_reason"), "end_turn");
    }
    return -1;
}

static void used(struct buf *talk, const struct ai_use *u, int n)
{
    ai_comma(talk); puts_(talk, "{\"role\":\"assistant\",\"content\":[");
    for (int i = 0; i < n; i++) {
        ai_comma(talk); puts_(talk, "{\"type\":\"tool_use\",\"id\":"); put_json(talk, u[i].id);
        puts_(talk, ",\"name\":"); put_json(talk, u[i].name); puts_(talk, ",\"input\":"); puts_(talk, u[i].args); puts_(talk, "}");
    }
    puts_(talk, "]}");
}
static void told(struct buf *talk, const struct ai_use *u, int n)
{
    ai_comma(talk); puts_(talk, "{\"role\":\"user\",\"content\":[");
    for (int i = 0; i < n; i++) {
        ai_comma(talk); puts_(talk, "{\"type\":\"tool_result\",\"tool_use_id\":"); put_json(talk, u[i].id);
        puts_(talk, ",\"content\":"); put_json(talk, u[i].told ? u[i].told : "{}"); puts_(talk, "}");
    }
    puts_(talk, "]}");
}

const struct ai_way ai_messages = { .path = "/messages", .auth = "x-api-key: %s", .headers = (const char *const[]){ "Content-Type: application/json", CLAUDE_VERSION, 0 },
    .tools = TOOLS_CLAUDE, .body = body, .read = read_, .part = part, .words = "text", .used = used, .told = told };
