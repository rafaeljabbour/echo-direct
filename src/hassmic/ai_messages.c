/* Claude's Messages API (docs: platform.claude.com) */
#include "ai.h"
#include "direct_wire.h"

static void body(struct buf *b, const struct ai_ask *a)
{
    puts_(b, "{\"model\":"); put_json(b, a->model);
    putf(b, ",\"max_tokens\":%d", a->most ? a->most : 4096);       /* (its thinking counts too) */
    if (a->effort[0]) { puts_(b, ",\"output_config\":{\"effort\":"); put_json(b, a->effort); puts_(b, "}"); }
    puts_(b, ",\"system\":"); put_json(b, a->about);
    if (a->tools->n) { puts_(b, ",\"tools\":["); put(b, a->tools->p, a->tools->n); puts_(b, a->last ? "],\"tool_choice\":{\"type\":\"none\"}" : "]"); }      /* (it wants to see the tools it used) */
    puts_(b, ",\"messages\":["); put(b, a->talk->p, a->talk->n); puts_(b, "]}");
}

static void read_(const struct json *j, struct ai_said *s)
{
    int all = json_get(j, 0, "content"), uses = json_streq(j, json_get(j, 0, "stop_reason"), "tool_use");
    s->refused = json_streq(j, json_get(j, 0, "stop_reason"), "refusal");
    s->cut = json_streq(j, json_get(j, 0, "stop_reason"), "max_tokens") || json_streq(j, json_get(j, 0, "stop_reason"), "model_context_window_exceeded");
    static const char *const read[] = { "input_tokens", "cache_read_input_tokens", "cache_creation_input_tokens" };       /* (the first is without the others) */
    for (int i = 0; i < 3; i++) s->read += json_int(j, json_get(j, json_get(j, 0, "usage"), read[i]), 0);
    if (uses) { puts_(&s->own, "{\"role\":\"assistant\",\"content\":"); wire_raw(&s->own, j, all); puts_(&s->own, "}"); }
    JSON_EACH(j, all, k) {
        if (uses && json_streq(j, json_get(j, k, "type"), "tool_use")) ai_add(s, wire_string(j, json_get(j, k, "id")), wire_string(j, json_get(j, k, "name")), wire_text(j, json_get(j, k, "input")), NULL);
        else if (!uses && json_streq(j, json_get(j, k, "type"), "text")) ai_say(s, j, json_get(j, k, "text"));
    }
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
    .tools = TOOLS_CLAUDE, .body = body, .read = read_, .used = used, .told = told };
