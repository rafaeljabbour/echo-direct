/* Chat Completions, as OpenAI had it first and nearly every other service and server at home has it */
#define _GNU_SOURCE                         /* strcasestr */
#include "ai.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "direct_wire.h"

static void body(struct buf *b, const struct ai_ask *a)
{
    puts_(b, "{\"model\":"); put_json(b, a->model);
    if (a->most) putf(b, ",\"max_tokens\":%d", a->most);
    if (a->effort[0]) { puts_(b, ",\"reasoning_effort\":"); put_json(b, a->effort); }
    if (a->tools->n) { puts_(b, ",\"tools\":["); put(b, a->tools->p, a->tools->n); puts_(b, a->last ? "],\"tool_choice\":\"none\"" : "]"); }
    puts_(b, ",\"messages\":["); ai_message(b, "system", a->about); ai_comma(b); put(b, a->talk->p, a->talk->n); puts_(b, "]}");
}

/* A server at home may put what its model thought in front of the answer, and only that is for the user.  Most give it in a field of its own, which is not
 * read here ("reasoning": Ollama, vLLM; "reasoning_content": llama.cpp, LM Studio).  It is in the text all the same with llama.cpp's --reasoning-format
 * none, vLLM without a parser, LM Studio unless told, and with a model whose marks the server does not know.  The marks are the models', as Open WebUI,
 * vLLM and llama.cpp know them (read 2026-12) */
static const struct { const char *from, *to; } thoughts[] = {
    { "<think>", "</think>" }, { "<thinking>", "</thinking>" }, { "<thought>", "</thought>" }, { "<reasoning>", "</reasoning>" }, { "<reason>", "</reason>" },
    { "<seed:think>", "</seed:think>" }, { "<mm:think>", "</mm:think>" }, { "[THINK]", "[/THINK]" }, { "\u25c1think\u25b7", "\u25c1/think\u25b7" },
    { "<|begin_of_thought|>", "<|end_of_thought|>" }, { "<|START_THINKING|>", "<|END_THINKING|>" }, { "<|channel>thought", "<channel|>" },
    { "<|channel|>analysis<|message|>", "<|channel|>final<|message|>" },
};
static const char *answer_of(const char *s)     /* S after it, "" when there is nothing else */
{
    size_t i = 0; const size_t n = sizeof thoughts / sizeof *thoughts;
    while (i < n) {
        const char *to = strcasestr(s, thoughts[i].to), *from = strcasestr(s, thoughts[i].from);
        while (isspace((unsigned char)*s)) s++;
        if (from == s && !to) return "";                    /* it never came to an end */
        if (to && (from == s || !from || from > to)) { s = to + strlen(thoughts[i].to); i = 0; }      /* (the first mark may be missing: some models find it in their prompt) */
        else i++;
    }
    return s;
}
static void say(struct ai_said *s, const struct json *j, int t)
{
    char *d = wire_lines(j, t);
    if (d) puts_(&s->text, answer_of(d));
    free(d);
}

static void read_(const struct json *j, struct ai_said *s)
{
    int one = json_first(j, json_get(j, 0, "choices")), its = json_get(j, one, "message"), uses = json_get(j, its, "tool_calls");
    s->cut = json_streq(j, json_get(j, one, "finish_reason"), "length");
    s->read = json_int(j, json_get(j, json_get(j, 0, "usage"), "prompt_tokens"), 0);
    if (json_len(j, uses) <= 0) {
        int c = json_get(j, its, "content"); say(s, j, c);
        if (json_type(j, c) == J_ARR) JSON_EACH(j, c, k) say(s, j, json_get(j, k, "text"));       /* (Mistral's, in parts: the others are its thoughts) */
        s->refused = json_type(j, json_get(j, its, "refusal")) == J_STR; return;
    }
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

const struct ai_way ai_chat = { .path = "/chat/completions", .auth = OPENAI_AUTH, .headers = (const char *const[]){ "Content-Type: application/json", 0 },
    .tools = TOOLS_CHAT, .body = body, .read = read_, .used = used, .told = told };
