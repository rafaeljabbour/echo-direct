/* OpenAI's Responses API.  Its models think while they have tools only here, and only here do they say which of their words
 * are for the user: over the older interface (ai_chat.c) both come as one text, and a question was heard twice */
#include "ai.h"
#include <string.h>
#include "direct_wire.h"

static void body(struct buf *b, const struct ai_ask *a)
{
    puts_(b, "{\"model\":"); put_json(b, a->model);
    puts_(b, ",\"store\":false");           /* (else it keeps every conversation for a month) */
    if (a->effort[0]) { puts_(b, ",\"reasoning\":{\"effort\":"); put_json(b, a->effort); puts_(b, "},\"include\":[\"reasoning.encrypted_content\"]"); }      /* its thoughts, to be given back */
    if (a->most) putf(b, ",\"max_output_tokens\":%d", a->most);
    if (a->along) puts_(b, ",\"stream\":true");
    puts_(b, ",\"instructions\":"); put_json(b, a->about);
    if (a->tools->n) { puts_(b, ",\"tools\":["); put(b, a->tools->p, a->tools->n); puts_(b, a->last ? "],\"tool_choice\":\"none\"" : "]"); }
    puts_(b, ",\"input\":["); put(b, a->talk->p, a->talk->n); puts_(b, "]}");
}

/* the words of its messages: those on the way (COMMENTARY), or the answer */
static int words(const struct json *j, int all, int commentary, struct ai_said *s)
{
    int n = 0;
    JSON_EACH(j, all, k) if (json_streq(j, json_get(j, k, "type"), "message") && json_streq(j, json_get(j, k, "phase"), "commentary") == commentary)
        JSON_EACH(j, json_get(j, k, "content"), c) { n += ai_say(s, j, json_get(j, c, "text")); s->refused |= json_streq(j, json_get(j, c, "type"), "refusal"); }
    return n;
}
static void read_(const struct json *j, struct ai_said *s)
{
    int all = json_get(j, 0, "output");
    s->cut = json_streq(j, json_get(j, json_get(j, 0, "incomplete_details"), "reason"), "max_output_tokens"); s->ended = json_streq(j, json_get(j, 0, "status"), "completed");
    s->read = json_int(j, json_get(j, json_get(j, 0, "usage"), "input_tokens"), 0);
    JSON_EACH(j, all, k) {
        ai_comma(&s->own); wire_raw(&s->own, j, k);
        if (json_streq(j, json_get(j, k, "type"), "function_call")) ai_add(s, wire_string(j, json_get(j, k, "call_id")), wire_string(j, json_get(j, k, "name")), wire_string(j, json_get(j, k, "arguments")), NULL);
    }
    if (!s->n && !words(j, all, 0, s)) words(j, all, 1, s);
}

/* The whole comes once more at its end */
static int part(const struct json *j, struct ai_part *p)
{
    char type[60]; int r = json_get(j, 0, "response"), item = json_get(j, 0, "item");
    json_str(j, json_get(j, 0, "type"), type, sizeof type);
    if (!strcmp(type, "response.output_item.added")) { p->kind = !json_streq(j, json_get(j, item, "phase"), "commentary"); p->sure = json_streq(j, json_get(j, item, "phase"), "final_answer"); }
    else if (!strcmp(type, "response.output_text.delta") && p->kind) ai_put(&p->text, j, json_get(j, 0, "delta"));
    else if (!strcmp(type, "response.completed") || !strcmp(type, "response.incomplete")) {
        int said = !strcmp(type, "response.completed"); wire_raw(&p->whole, j, r); p->done = 1;
        JSON_EACH(j, json_get(j, r, "output"), k) said &= json_streq(j, json_get(j, k, "type"), "message") || json_streq(j, json_get(j, k, "type"), "reasoning");
        p->sure |= said;                    /* (a model that names no phases) */
    }
    else if (!strcmp(type, "response.failed")) return json_get(j, r, "error") >= 0 ? json_get(j, r, "error") : 0;
    return -1;
}

static void used(struct buf *talk, const struct ai_use *u, int n)
{
    for (int i = 0; i < n; i++) {
        ai_comma(talk); puts_(talk, "{\"type\":\"function_call\",\"call_id\":"); put_json(talk, u[i].id);
        puts_(talk, ",\"name\":"); put_json(talk, u[i].name); puts_(talk, ",\"arguments\":"); put_json(talk, u[i].args); puts_(talk, "}");
    }
}
static void told(struct buf *talk, const struct ai_use *u, int n)
{
    for (int i = 0; i < n; i++) {
        ai_comma(talk); puts_(talk, "{\"type\":\"function_call_output\",\"call_id\":"); put_json(talk, u[i].id);
        puts_(talk, ",\"output\":"); put_json(talk, u[i].told ? u[i].told : "{}"); puts_(talk, "}");
    }
}

const struct ai_way ai_responses = { .path = "/responses", .auth = OPENAI_AUTH, .headers = (const char *const[]){ "Content-Type: application/json", 0 },
    .tools = TOOLS_OPENAI, .body = body, .read = read_, .part = part, .words = "input_text", .used = used, .told = told };
