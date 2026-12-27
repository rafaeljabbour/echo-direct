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
    if (a->along) puts_(b, ",\"stream\":true");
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
/* S after it, "" when there is nothing else.  GROWS: more of S may come, so a mark may be there in part.  *MIXED 1: a first mark was missing */
static const char *answer_of(const char *s, int grows, int *mixed)
{
    size_t i = 0; const size_t n = sizeof thoughts / sizeof *thoughts;
    while (i < n) {
        const char *to = strcasestr(s, thoughts[i].to), *from = strcasestr(s, thoughts[i].from);
        while (isspace((unsigned char)*s)) s++;
        if (from == s && !to) return "";                    /* it never came to an end */
        if (to && (from == s || !from || from > to)) { *mixed |= from != s; s = to + strlen(thoughts[i].to); i = 0; }      /* (the first mark may be missing: some models find it in their prompt) */
        else i++;
    }
    while (isspace((unsigned char)*s)) s++;
    for (i = 0; grows && i < n; i++) if (!strncasecmp(s, thoughts[i].from, strlen(s))) return "";
    return s;
}
static void say(struct ai_said *s, const struct json *j, int t)
{
    char *d = wire_lines(j, t);
    if (d) puts_(&s->text, answer_of(d, 0, &s->mixed));
    free(d);
}

static void read_(const struct json *j, struct ai_said *s)
{
    int one = json_first(j, json_get(j, 0, "choices")), its = json_get(j, one, "message"), uses = json_get(j, its, "tool_calls");
    s->cut = json_streq(j, json_get(j, one, "finish_reason"), "length"); s->ended = json_streq(j, json_get(j, one, "finish_reason"), "stop");
    s->read = json_int(j, json_get(j, json_get(j, 0, "usage"), "prompt_tokens"), 0);
    if (json_len(j, uses) <= 0) {
        int c = json_get(j, its, "content"); say(s, j, c);
        if (json_type(j, c) == J_ARR) JSON_EACH(j, c, k) say(s, j, json_get(j, k, "text"));       /* (Mistral's, in parts: the others are its thoughts) */
        s->refused = json_type(j, json_get(j, its, "refusal")) == J_STR; return;
    }
    puts_(&s->own, "{\"role\":\"assistant\",\"content\":"); wire_raw(&s->own, j, json_get(j, its, "content")); puts_(&s->own, ",\"tool_calls\":"); wire_raw(&s->own, j, uses); puts_(&s->own, "}");
    JSON_EACH(j, uses, k) { int f = json_get(j, k, "function"); ai_add(s, wire_string(j, json_get(j, k, "id")), wire_string(j, json_get(j, f, "name")), wire_string(j, json_get(j, f, "arguments")), NULL); }
}

/* In pieces, each with what is new.  A tool's use has a number, or none (Gemini), or all have the same (older Ollamas): a new id is a new one */
static struct ai_call *call_of(struct ai_part *p, const struct json *j, int t)
{
    long long at = json_int(j, json_get(j, t, "index"), -1); char *id = wire_string(j, json_get(j, t, "id")); int i = p->calls - 1;
    if (id && !id[0]) { free(id); id = NULL; }
    while (i >= 0 && at >= 0 && p->call[i].at != at) i--;
    if (i >= 0 && (!id || (p->call[i].id && !strcmp(id, p->call[i].id)))) { free(id); return &p->call[i]; }
    struct ai_call *more = realloc(p->call, (size_t)(p->calls + 1) * sizeof *more);
    if (!more) { free(id); p->whole.bad = 1; return NULL; }
    p->call = more; more += p->calls++; *more = (struct ai_call){ .at = at, .id = id };
    return more;
}
static int part(const struct json *j, struct ai_part *p)
{
    int one = json_first(j, json_get(j, 0, "choices")), d = json_get(j, one, "delta"), c = json_get(j, d, "content"), mixed = 0; const size_t had = p->words.n;
    ai_put(&p->words, j, c); if (json_type(j, c) == J_ARR) JSON_EACH(j, c, k) ai_put(&p->words, j, json_get(j, k, "text"));
    ai_put(&p->sign, j, json_get(j, d, "refusal"));
    JSON_EACH(j, json_get(j, d, "tool_calls"), t) {
        struct ai_call *u = call_of(p, j, t); int f = json_get(j, t, "function"); if (!u) break;
        ai_put(&u->name, j, json_get(j, f, "name")); ai_put(&u->args, j, json_get(j, f, "arguments"));
        for (int k = json_first(j, t); k >= 0; k = json_next(j, t, json_next(j, t, k))) {       /* (what a service wants to see again: Gemini's extra_content) */
            char name[80]; json_str(j, k, name, sizeof name);
            if (strcmp(name, "index") && strcmp(name, "id") && strcmp(name, "type") && strcmp(name, "function")) { puts_(&u->more, ","); wire_raw(&u->more, j, k); puts_(&u->more, ":"); wire_raw(&u->more, j, json_next(j, t, k)); }
        }
    }
    const char *all = p->words.n ? p->words.p : "";
    if (p->text.n && !strpbrk(all + had, ">]\u25b7")) puts_(&p->text, all + had);      /* (what every last mark ends with) */
    else { p->text.n = 0; puts_(&p->text, answer_of(all, 1, &mixed)); if (mixed) p->text.n = 0; }
    if (json_type(j, json_get(j, one, "finish_reason")) != J_STR) return -1;
    puts_(&p->whole, "{\"choices\":[{\"finish_reason\":"); wire_raw(&p->whole, j, json_get(j, one, "finish_reason")); puts_(&p->whole, ",\"message\":{\"role\":\"assistant\",\"content\":");
    if (p->words.n) put_json(&p->whole, p->words.p); else puts_(&p->whole, "null");
    if (p->sign.n) { puts_(&p->whole, ",\"refusal\":"); put_json(&p->whole, p->sign.p); }
    if (p->calls) puts_(&p->whole, ",\"tool_calls\":[");
    for (int i = 0; i < p->calls; i++) {
        struct ai_call *u = &p->call[i]; ai_comma(&p->whole); puts_(&p->whole, "{\"id\":"); put_json(&p->whole, u->id ? u->id : ""); puts_(&p->whole, ",\"type\":\"function\",\"function\":{\"name\":"); put_json(&p->whole, u->name.n ? u->name.p : "");
        puts_(&p->whole, ",\"arguments\":"); put_json(&p->whole, u->args.n ? u->args.p : "{}"); puts_(&p->whole, "}"); if (u->more.n) puts_(&p->whole, u->more.p); puts_(&p->whole, "}");
    }
    puts_(&p->whole, p->calls ? "]}}]}" : "}}]}"); p->done = 1; p->sure = !p->calls && !p->sign.n && json_streq(j, json_get(j, one, "finish_reason"), "stop");
    return -1;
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
    .tools = TOOLS_CHAT, .body = body, .read = read_, .part = part, .mixes = 1, .used = used, .told = told };
