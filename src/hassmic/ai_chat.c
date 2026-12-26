/* Chat Completions, as OpenAI had it first and nearly every other service and server at home has it */
#include "ai.h"
#include "direct_wire.h"

static void body(struct buf *b, const struct ai_ask *a)
{
    puts_(b, "{\"model\":"); put_json(b, a->model);
    if (a->effort[0]) { puts_(b, ",\"reasoning_effort\":"); put_json(b, a->effort); }
    if (a->tools->n) { puts_(b, ",\"tools\":["); put(b, a->tools->p, a->tools->n); puts_(b, a->last ? "],\"tool_choice\":\"none\"" : "]"); }
    puts_(b, ",\"messages\":["); ai_message(b, "system", a->about); ai_comma(b); put(b, a->talk->p, a->talk->n); puts_(b, "]}");
}

static void read_(const struct json *j, struct ai_said *s)
{
    int its = json_get(j, json_first(j, json_get(j, 0, "choices")), "message"), uses = json_get(j, its, "tool_calls");
    if (json_len(j, uses) <= 0) { ai_say(s, j, json_get(j, its, "content")); s->refused = json_type(j, json_get(j, its, "refusal")) == J_STR; return; }
    puts_(&s->own, "{\"role\":\"assistant\",\"content\":"); wire_raw(&s->own, j, json_get(j, its, "content")); puts_(&s->own, ",\"tool_calls\":"); wire_raw(&s->own, j, uses); puts_(&s->own, "}");
    JSON_EACH(j, uses, k) { int f = json_get(j, k, "function"); ai_add(s, wire_string(j, json_get(j, k, "id")), wire_string(j, json_get(j, f, "name")), wire_string(j, json_get(j, f, "arguments")), NULL); }
}

static void used(struct buf *talk, const struct ai_use *u, int n)
{
    ai_comma(talk); puts_(talk, "{\"role\":\"assistant\",\"content\":null,\"tool_calls\":[");
    for (int i = 0; i < n; i++) {
        ai_comma(talk); puts_(talk, "{\"id\":"); put_json(talk, u[i].id);
        puts_(talk, ",\"type\":\"function\",\"function\":{\"name\":"); put_json(talk, u[i].name); puts_(talk, ",\"arguments\":"); put_json(talk, u[i].args); puts_(talk, "}}");
    }
    puts_(talk, "]}");
}
static void told(struct buf *talk, const struct ai_use *u, int n)
{
    for (int i = 0; i < n; i++) {
        ai_comma(talk); puts_(talk, "{\"role\":\"tool\",\"tool_call_id\":"); put_json(talk, u[i].id);
        puts_(talk, ",\"content\":"); put_json(talk, u[i].told ? u[i].told : "{}"); puts_(talk, "}");
    }
}

/* (the least effort: OpenAI's own models, reached over somebody else, take tools here only without any) */
const struct ai_way ai_chat = { .path = "/chat/completions", .auth = OPENAI_AUTH, .headers = (const char *const[]){ "Content-Type: application/json", 0 },
    .effort = "", .least = "none", .tools = TOOLS_CHAT, .body = body, .read = read_, .used = used, .told = told };
