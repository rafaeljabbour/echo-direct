#include "direct_fault.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "clock.h"
#include "http.h"
#include "json.h"
#include "logread.h"

const struct trouble_word troubles[T_KINDS] = {
    [T_NONE] = { "none", OWN_NONE, OWN_NONE }, [T_CUT] = { "cut", OWN_NONE, OWN_NONE }, [T_HERE] = { "occupied", OWN_NONE, OWN_NONE },      /* (T_HERE is nothing of the service's: `fault_said` is what to say) */
    [T_REACH] = { "unreachable", OWN_AI_REACH, OWN_HEAR_REACH },
    [T_CERT] = { "cert", OWN_AI_CERT, OWN_HEAR_CERT },
    [T_CLOCK] = { "clock", OWN_CLOCK, OWN_CLOCK },
    [T_KEY] = { "key", OWN_AI_KEY, OWN_HEAR_KEY },
    [T_CREDIT] = { "credit", OWN_AI_CREDIT, OWN_HEAR_CREDIT },
    [T_BUSY] = { "busy", OWN_AI_BUSY, OWN_HEAR_BUSY },
    [T_MODEL] = { "model", OWN_AI_MODEL, OWN_HEAR_MODEL },
    [T_DOWN] = { "down", OWN_AI_DOWN, OWN_HEAR_DOWN },
    [T_SLOW] = { "slow", OWN_AI_SLOW, OWN_HEAR_SLOW },
    [T_REFUSED] = { "refused", OWN_AI_REFUSED, OWN_HEAR_REFUSED },
    [T_ODD] = { "odd", OWN_AI_ODD, OWN_HEAR_ODD },
    [T_ROOM] = { "room", OWN_AI_ROOM, OWN_HEAR_REFUSED },
};
__thread char fault_said[240];

/* ERR, http.c's or ws.c's, ended a request without an answer.  No certificate is valid by a clock that nobody has set */
static enum trouble unanswered(const char *err) { return http_cert_refused(err) ? clock_synced() ? T_CERT : T_CLOCK : http_too_slow(err) ? T_SLOW : T_REACH; }

/* S speaks of money that is used up or of a limit on it that was reached, in the words the services have for that */
static int of_money(const char *s) { return strcasestr(s, "credit balance") || strcasestr(s, "usage limit") || strcasestr(s, "spend limit") || strcasestr(s, "exceeded your current quota"); }

/* STATUS and the body of an error.  The services put different things under one status: OpenAI's 429 is too many
 * requests, no credit, or a limit on spending that somebody set; Anthropic says 400 for no credit and for a spending limit, Gemini 400 for
 * a wrong key and 429 for a used up quota.  KIND is the service's general word for it (OpenAI's error.type), and settles it where it says insufficient_quota, whatever
 * the code is called.  A code without that is read as the message is: by its words (organization_spend_limit_exceeded, credit_balance_exhausted) */
static enum trouble trouble_from(int status, const char *code, const char *kind)
{
    char named[64]; size_t n = 0;
    for (; code[n] && n < sizeof named - 1; n++) named[n] = code[n] == '_' ? ' ' : code[n];
    named[n] = 0;
    if (status == 402 || !strcmp(kind, "insufficient_quota") || !strcmp(code, "insufficient_quota") || !strcmp(code, "billing_hard_limit_reached") || of_money(fault_said) || of_money(named) ||
        (status == 429 && strcasestr(fault_said, "billing"))) return T_CREDIT;
    if (status == 401 || status == 403 || !strcmp(code, "invalid_api_key") || (status != 429 && strcasestr(fault_said, "api key"))) return T_KEY;
    if (status == 429 || strstr(code, "rate_limit")) return T_BUSY;
    /* longer than the model takes: llama.cpp, Ollama, LM Studio, vLLM, OpenAI; Claude; Gemini (their words, read 2026-12) */
    if (strcasestr(fault_said, "context length") || strcasestr(fault_said, "context size") || strcasestr(fault_said, "context window") || strcasestr(fault_said, "prompt is too long") || strcasestr(fault_said, "input token count")) return T_ROOM;
    if (status == 404 || !strcmp(code, "model_not_found")) return T_MODEL;
    return status >= 500 ? T_DOWN : T_REFUSED;
}
enum trouble trouble_of(int status, const struct buf *b)
{
    struct json j = { 0 }; char code[64] = "", kind[64] = ""; fault_said[0] = 0;
    if (b->p && !json_parse(&j, b->p, b->n)) {
        int o = json_type(&j, 0) == J_ARR ? json_first(&j, 0) : 0, e = json_get(&j, o, "error");
        if (e < 0 && (e = json_get(&j, o, "detail")) < 0) e = o;       /* (Mistral and older vLLMs have it without a frame, servers made with FastAPI call that "detail") */
        if (json_type(&j, e) == J_STR) json_str(&j, e, fault_said, sizeof fault_said);
        else { field_str(&j, e, "message", "", fault_said, sizeof fault_said); field_str(&j, e, "code", "", code, sizeof code); field_str(&j, e, "type", "", kind, sizeof kind); }
    }
    json_free(&j);
    return trouble_from(status, code, kind);
}

/* What F means, for the one who asked: `fault_said` has the service's own words then */
enum trouble fault_trouble(const struct fault *f)
{
    if (f->status == FAULT_CUT) return T_CUT;
    if (f->status == FAULT_ODD) { snprintf(fault_said, sizeof fault_said, "%.239s", f->said); return T_ODD; }
    if (f->status == FAULT_BUSY) { snprintf(fault_said, sizeof fault_said, "%.239s", f->said); return T_HERE; }
    if (f->said[0] == '{' || f->said[0] == '[') return trouble_of(f->status, &(struct buf){ .p = (char *)f->said, .n = strlen(f->said) });      /* the body of a refusal */
    snprintf(fault_said, sizeof fault_said, "%.239s", f->said);
    if (f->status == 400 && strcasestr(fault_said, "is not found")) return T_MODEL;       /* (Gemini closes with 1008 and "models/x is not found for API version ...") */
    return f->status ? trouble_from(f->status, f->code, "") : unanswered(fault_said);
}
/* The same for a request, and for the log.  BODY: all that the server said, NULL what is in F */
enum trouble failed_with(const char *what, const struct fault *f, const struct buf *body)
{
    fault_said[0] = 0;
    enum trouble t = f->status > 0 && body ? trouble_of(f->status, body) : fault_trouble(f);
    if (t == T_CUT) return t;
    if (f->status <= 0) { fprintf(stderr, "direct: %s: %s\n", what, f->said); return t; }
    fprintf(stderr, "direct: %s: refused with %d (%s)\n", what, f->status, troubles[t].id);
    if (fault_said[0]) log_private("direct: %s said: %s", what, fault_said);
    return t;
}

static const struct { const char *word; int wants; } wishes[] = {
    { "stream", WANTS_NO_STREAM }, { "effort", WANTS_NO_EFFORT }, { "thinking", WANTS_NO_EFFORT }, { "tool", WANTS_NO_TOOLS },
    { "voice", WANTS_VOICE }, { "language", WANTS_LANGUAGE }, { "character", WANTS_SHORTER }, { "length", WANTS_SHORTER }, { "too long", WANTS_SHORTER },
};
int fault_wants(const char *words)
{
    int wants = 0;
    for (size_t i = 0; i < sizeof wishes / sizeof *wishes; i++) if (strcasestr(words, wishes[i].word)) wants |= wishes[i].wants;
    return strcasestr(words, "upstream") ? wants & ~WANTS_NO_STREAM : wants;       /* (a proxy's word for the server behind it, which failed) */
}
