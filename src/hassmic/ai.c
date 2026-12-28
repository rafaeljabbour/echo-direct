#include "ai.h"
#include <stdlib.h>
#include <string.h>
#include "direct_catalog.h"
#include "direct_wire.h"

extern const struct ai_way ai_messages, ai_responses, ai_chat;
/* Where each lists its models (developers.openai.com/api/reference, platform.claude.com/docs/en/api/models/list, ai.google.dev/api/models,
 * read 2026-12).  Gemini's list at its OpenAI-style address does not say what a model is for, its own does.
 * Its list of voices (/voices) is of no use to anyone who picks one: 2150 in December 2026, mostly like "ar-001-advisor-1" */
static const struct model_list
    list_openai = { .path = "/models", .auth = OPENAI_AUTH, .headers = (const char *const[]){ 0 } },
    list_claude = { .path = "/models?limit=1000", .auth = "x-api-key: %s", .headers = (const char *const[]){ CLAUDE_VERSION, 0 } },
    list_gemini = { .cut = GEMINI_CUT, .path = "/models?pageSize=1000", .before = "models/", .auth = GEMINI_AUTH, .headers = (const char *const[]){ 0 } };

/* The services with a way, a list or habits of their own.  All others are a row at the end and an entry in catalog.json, which also has the usual effort of each it knows: low
 * where the service knows it, since Gemini 3.8 Flash answered in 1.9 s with it and in 3.2 s when left to itself (2026-12-26, medians).  Of others nobody knows, and "none" there
 * because OpenAI's models, reached over somebody else, take tools only so */
static const struct ai_service services[] = {
    { "openai", "openai", &ai_responses, "", "", &list_openai },
    { "anthropic", "anthropic", &ai_messages, "", "", &list_claude },
    { "gemini", "openai", &ai_chat, "", "", &list_gemini },
    { NULL, "openai", &ai_chat, "", "none", &list_openai },          /* others that say they are as OpenAI are as it was first */
    { NULL, "anthropic", &ai_messages, "low", "", &list_claude },
};
const char *ai_api(const char *api)
{
    for (size_t i = 0; i < sizeof services / sizeof *services; i++) if (!strcmp(services[i].api, api)) return services[i].api;
    return services[0].api;
}
const struct ai_service *ai_at(const char *api, const char *base)
{
    size_t i = 0; char id[20];
    api = ai_api(api);
    catalog_at(api, base, "think", id);
    while (strcmp(services[i].api, api) || (services[i].id && strcmp(services[i].id, id))) i++;
    return &services[i];
}

void ai_free(struct ai_said *s)
{
    for (int i = 0; i < s->n; i++) { free(s->use[i].id); free(s->use[i].name); free(s->use[i].args); free(s->use[i].told); free(s->use[i].say); }
    free(s->use); buf_free(&s->text); buf_free(&s->own); memset(s, 0, sizeof *s);
}
int ai_add(struct ai_said *s, char *id, char *name, char *args, char *told)
{
    if (!id) id = strdup("");               /* (some servers at home leave them out) */
    if (!args) args = strdup("{}");
    struct ai_use *u = id && name && args ? realloc(s->use, (size_t)(s->n + 1) * sizeof *u) : NULL;
    if (!u) { free(id); free(name); free(args); free(told); s->own.bad = 1; return -1; }
    s->use = u; u[s->n++] = (struct ai_use){ id, name, args, told, NULL };
    return 0;
}

void ai_comma(struct buf *b) { if (b->n && !strchr("[{", b->p[b->n - 1])) puts_(b, ","); }
void ai_message(struct buf *talk, const char *role, const char *text)
{
    ai_comma(talk); puts_(talk, "{\"role\":\""); puts_(talk, role); puts_(talk, "\",\"content\":"); put_json(talk, text); puts_(talk, "}");
}
void ai_question(struct buf *talk, const struct ai_way *way, const char *q, const char *now)
{
    const char *const part[] = { q, now }; struct buf one = { 0 };
    if (now[0] && way->words) {
        ai_comma(talk); puts_(talk, "{\"role\":\"user\",\"content\":[");
        for (int i = 0; i < 2; i++) { putf(talk, "%s{\"type\":\"%s\",\"text\":", i ? "," : "", way->words); put_json(talk, part[i]); puts_(talk, "}"); }
        puts_(talk, "]}"); return;
    }
    puts_(&one, q); if (now[0]) { puts_(&one, "\n"); puts_(&one, now); }
    ai_message(talk, "user", one.p ? one.p : ""); talk->bad |= one.bad; buf_free(&one);
}
void ai_put(struct buf *b, const struct json *j, int t) { char *d = wire_lines(j, t); if (d) puts_(b, d); free(d); }
int ai_say(struct ai_said *s, const struct json *j, int t) { size_t n = s->text.n; ai_put(&s->text, j, t); return s->text.n > n; }
void ai_part_free(struct ai_part *p)
{
    for (int i = 0; i < p->calls; i++) { free(p->call[i].id); buf_free(&p->call[i].name); buf_free(&p->call[i].args); buf_free(&p->call[i].more); }
    free(p->call); buf_free(&p->whole); buf_free(&p->text); buf_free(&p->words); buf_free(&p->sign); memset(p, 0, sizeof *p);
}
