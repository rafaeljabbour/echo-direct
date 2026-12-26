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

/* Low effort where the service knows it: Gemini 3.8 Flash answered in 1.9 s with it and in 3.2 s when left to itself (2026-12-26, medians).  Of others nobody
 * knows, and "none" there because OpenAI's models, reached over somebody else, take tools only so */
static const struct ai_service services[] = {
    { "openai", "openai", OPENAI, &ai_responses, "low", "", &list_openai },
    { "anthropic", "anthropic", "https://api.anthropic.com/v1", &ai_messages, "low", "", &list_claude },
    { "gemini", "openai", GEMINI, &ai_chat, "low", "", &list_gemini },
    { "other", "openai", NULL, &ai_chat, "", "none", &list_openai },          /* others that say they are as OpenAI are as it was first */
    { "other", "anthropic", NULL, &ai_messages, "low", "", &list_claude },
};
#define SERVICES (sizeof services / sizeof *services)

const char *ai_url(const char *api) { return !strcmp(api, "anthropic") ? services[1].base : openai_url(); }
const struct ai_service *ai_at(const char *api, const char *base)
{
    size_t i = 0; base = wire_known(base);
    if (strcmp(api, "anthropic")) api = "openai";
    while (strcmp(services[i].api, api) || (services[i].base && strcmp(services[i].base, base))) i++;
    return &services[i];
}
void ai_services(struct buf *b)
{
    for (size_t i = 0; i < SERVICES && services[i].base; i++) {
        puts_(b, i ? ",{\"id\":" : "[{\"id\":"); put_json(b, services[i].id); puts_(b, ",\"goes_to\":"); put_json(b, services[i].base);
        puts_(b, ",\"think\":"); catalog_put(b, services[i].id, "think"); puts_(b, "}");
    }
    puts_(b, "]");
}

void ai_free(struct ai_said *s)
{
    for (int i = 0; i < s->n; i++) { free(s->use[i].id); free(s->use[i].name); free(s->use[i].args); free(s->use[i].told); }
    free(s->use); buf_free(&s->text); buf_free(&s->own); memset(s, 0, sizeof *s);
}
int ai_add(struct ai_said *s, char *id, char *name, char *args, char *told)
{
    if (!id) id = strdup("");               /* (some servers at home leave them out) */
    if (!args) args = strdup("{}");
    struct ai_use *u = id && name && args ? realloc(s->use, (size_t)(s->n + 1) * sizeof *u) : NULL;
    if (!u) { free(id); free(name); free(args); free(told); s->own.bad = 1; return -1; }
    s->use = u; u[s->n++] = (struct ai_use){ id, name, args, told };
    return 0;
}

void ai_comma(struct buf *b) { if (b->n && !strchr("[{", b->p[b->n - 1])) puts_(b, ","); }
void ai_message(struct buf *talk, const char *role, const char *text)
{
    ai_comma(talk); puts_(talk, "{\"role\":\""); puts_(talk, role); puts_(talk, "\",\"content\":"); put_json(talk, text); puts_(talk, "}");
}
void ai_put(struct buf *b, const struct json *j, int t) { char *d = wire_lines(j, t); if (d) puts_(b, d); free(d); }
int ai_say(struct ai_said *s, const struct json *j, int t) { size_t n = s->text.n; ai_put(&s->text, j, t); return s->text.n > n; }
void ai_part_free(struct ai_part *p)
{
    for (int i = 0; i < p->calls; i++) { free(p->call[i].id); buf_free(&p->call[i].name); buf_free(&p->call[i].args); buf_free(&p->call[i].more); }
    free(p->call); buf_free(&p->whole); buf_free(&p->text); buf_free(&p->words); buf_free(&p->sign); memset(p, 0, sizeof *p);
}
