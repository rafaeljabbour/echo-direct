#include "ai.h"
#include <stdlib.h>
#include <string.h>
#include "direct_catalog.h"
#include "direct_wire.h"
#include "speech.h"

extern const struct ai_way ai_messages, ai_responses, ai_chat;
static const struct ai_service services[] = {
    { "openai", "openai", OPENAI, &ai_responses },
    { "anthropic", "anthropic", "https://api.anthropic.com/v1", &ai_messages },
    { "gemini", "openai", "https://generativelanguage.googleapis.com/v1beta/openai", &ai_chat },
    { "other", "openai", NULL, &ai_chat },          /* others that say they are as OpenAI are as it was first */
    { "other", "anthropic", NULL, &ai_messages },
};
#define SERVICES (sizeof services / sizeof *services)

const char *ai_url(const char *api) { return !strcmp(api, "anthropic") ? services[1].base : openai_url(); }
const struct ai_service *ai_at(const char *api, const char *base)
{
    size_t i = 0;
    if (!strcmp(base, openai_url())) base = OPENAI;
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
int ai_say(struct ai_said *s, const struct json *j, int t)
{
    char *d = wire_string(j, t); int some = d && d[0];
    if (some) puts_(&s->text, d);
    free(d);
    return some;
}
