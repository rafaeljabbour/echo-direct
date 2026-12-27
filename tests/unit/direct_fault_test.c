/* What it means when a service gives no answer (src/hassmic/direct_fault.c), under ASan: the status and the body of a refusal as the companies and the
 * servers at home write them, a line that broke, what a refusal's words are about, and that each kind of trouble has a word of its own. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/hassmic/direct_fault.h"

/* in the place of http.c, clock.c, logread.c and direct_wire.c */
static int synced = 1; static char logged[600];
int http_cert_refused(const char *err) { return strstr(err, "certificate") != NULL; }
int http_too_slow(const char *err) { return strstr(err, "too slow") != NULL; }
int clock_synced(void) { return synced; }
int fault_is(struct fault *f, int status, const char *words) { f->status = status; snprintf(f->said, sizeof f->said, "%s", words); return -1; }
void log_private(const char *fmt, ...) { va_list a; va_start(a, fmt); vsnprintf(logged, sizeof logged, fmt, a); va_end(a); }

#define IS(got, want) do { enum trouble t_ = (got); if (t_ != (want)) { fprintf(stderr, "%d: %s, said \"%s\"\n", __LINE__, troubles[t_].id, fault_said); abort(); } } while (0)
#define SAID(words) do { if (strcmp(fault_said, words)) { fprintf(stderr, "%d: said \"%s\"\n", __LINE__, fault_said); abort(); } } while (0)

/* A refusal: its status, its body, what it is, and the service's own words in it */
static const struct { int status; const char *body; enum trouble t; const char *said; } refusals[] = {
    /* OpenAI, and all that write as it does */
    { 429, "{\"error\":{\"message\":\"You exceeded your current quota, please check your plan and billing details.\",\"type\":\"insufficient_quota\",\"param\":null,\"code\":\"insufficient_quota\"}}", T_CREDIT,
      "You exceeded your current quota, please check your plan and billing details." },
    { 429, "{\"error\":{\"message\":\"Rate limit reached for m-1 in organization org-1 on requests per min.\",\"type\":\"requests\",\"code\":\"rate_limit_exceeded\"}}", T_BUSY, "Rate limit reached for m-1 in organization org-1 on requests per min." },
    { 400, "{\"error\":{\"message\":\"Slow down.\",\"code\":\"rate_limit_exceeded\"}}", T_BUSY, "Slow down." },
    { 401, "{\"error\":{\"message\":\"Incorrect API key provided: sk-inven*****.\",\"type\":\"invalid_request_error\",\"code\":\"invalid_api_key\"}}", T_KEY, "Incorrect API key provided: sk-inven*****." },
    { 400, "{\"error\":{\"message\":\"Bad key.\",\"code\":\"invalid_api_key\"}}", T_KEY, "Bad key." },
    { 404, "{\"error\":{\"message\":\"The model `m-0` does not exist or you do not have access to it.\",\"type\":\"invalid_request_error\",\"code\":\"model_not_found\"}}", T_MODEL, "The model `m-0` does not exist or you do not have access to it." },
    { 400, "{\"error\":{\"message\":\"The model `m-0` has been deprecated.\",\"code\":\"model_not_found\"}}", T_MODEL, "The model `m-0` has been deprecated." },
    { 400, "{\"error\":{\"message\":\"This model's maximum context length is 8192 tokens.\",\"type\":\"invalid_request_error\",\"code\":\"context_length_exceeded\"}}", T_ROOM, "This model's maximum context length is 8192 tokens." },
    { 400, "{\"error\":{\"message\":\"Unsupported value: 'reasoning_effort' does not support 'minimal' with this model.\",\"type\":\"invalid_request_error\",\"code\":\"unsupported_value\"}}", T_REFUSED,
      "Unsupported value: 'reasoning_effort' does not support 'minimal' with this model." },
    { 400, "{\"error\":{\"message\":\"Billing hard limit has been reached\",\"code\":\"billing_hard_limit_reached\"}}", T_CREDIT, "Billing hard limit has been reached" },
    { 429, "{\"error\":{\"message\":\"Please check your billing.\"}}", T_CREDIT, "Please check your billing." },
    { 402, "{\"error\":{\"message\":\"Payment required\"}}", T_CREDIT, "Payment required" },
    /* a limit on spending that somebody set, or no credit (developers.openai.com/api/docs/guides/error-codes, read 2026-12-27): 429, the general word in "type".  The messages are made up: nobody here has seen the real ones */
    { 429, "{\"error\":{\"message\":\"No.\",\"type\":\"insufficient_quota\",\"code\":\"project_spend_limit_exceeded\"}}", T_CREDIT, "No." },
    { 429, "{\"error\":{\"message\":\"No.\",\"type\":\"insufficient_quota\",\"code\":\"a_name_that_comes_later\"}}", T_CREDIT, "No." },
    { 429, "{\"error\":{\"message\":\"No.\",\"type\":\"insufficient_quota\"}}", T_CREDIT, "No." },
    /* the same without that word: the code is read as a message is */
    { 429, "{\"error\":{\"message\":\"No.\",\"code\":\"credit_balance_exhausted\"}}", T_CREDIT, "No." },
    { 429, "{\"error\":{\"message\":\"No.\",\"code\":\"organization_spend_limit_exceeded\"}}", T_CREDIT, "No." },
    { 429, "{\"error\":{\"message\":\"No.\",\"code\":\"project_spend_limit_exceeded\"}}", T_CREDIT, "No." },
    { 429, "{\"error\":{\"message\":\"No.\",\"code\":\"api_key_spend_limit_exceeded\"}}", T_CREDIT, "No." },
    { 429, "{\"error\":{\"message\":\"No.\",\"code\":\"organization_usage_limit_exceeded\"}}", T_CREDIT, "No." },
    { 429, "{\"error\":{\"message\":\"No.\",\"type\":\"tokens\",\"code\":\"rate_limit_exceeded\"}}", T_BUSY, "No." },       /* (a limit too, but of speed) */
    { 429, "{\"error\":{\"message\":\"No.\",\"code\":\"429\"}}", T_BUSY, "No." },
    { 503, "{\"error\":{\"message\":\"The server is overloaded.\"}}", T_DOWN, "The server is overloaded." },
    /* Anthropic: 400 for no credit and for a spending limit, and no code */
    { 400, "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"Your credit balance is too low to access the Anthropic API. Please go to Plans & Billing to upgrade or purchase credits.\"}}", T_CREDIT,
      "Your credit balance is too low to access the Anthropic API. Please go to Plans & Billing to upgrade or purchase credits." },
    { 400, "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"You have reached your specified API usage limits. You will regain access on 2027-01-01 at 00:00 UTC.\"}}", T_CREDIT,
      "You have reached your specified API usage limits. You will regain access on 2027-01-01 at 00:00 UTC." },
    { 401, "{\"type\":\"error\",\"error\":{\"type\":\"authentication_error\",\"message\":\"invalid x-api-key\"}}", T_KEY, "invalid x-api-key" },
    { 403, "{\"type\":\"error\",\"error\":{\"type\":\"permission_error\",\"message\":\"Your API key does not have permission to use the specified resource.\"}}", T_KEY, "Your API key does not have permission to use the specified resource." },
    { 429, "{\"type\":\"error\",\"error\":{\"type\":\"rate_limit_error\",\"message\":\"This request would exceed your organization's rate limit.\"}}", T_BUSY, "This request would exceed your organization's rate limit." },
    { 400, "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"prompt is too long: 250000 tokens > 200000 maximum\"}}", T_ROOM, "prompt is too long: 250000 tokens > 200000 maximum" },
    { 404, "{\"type\":\"error\",\"error\":{\"type\":\"not_found_error\",\"message\":\"model: m-0\"}}", T_MODEL, "model: m-0" },
    { 529, "{\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}", T_DOWN, "Overloaded" },
    /* Gemini: 400 for a wrong key, 429 for a used up quota, a number as its code, and an array around it where the answer was to come in pieces */
    { 400, "{\"error\":{\"code\":400,\"message\":\"API key not valid. Please pass a valid API key.\",\"status\":\"INVALID_ARGUMENT\"}}", T_KEY, "API key not valid. Please pass a valid API key." },
    { 400, "{\"error\":{\"code\":400,\"message\":\"Please pass a valid API key.\",\"status\":\"INVALID_ARGUMENT\"}}", T_KEY, "Please pass a valid API key." },      /* (what was given does not even look like one) */
    { 429, "{\"error\":{\"message\":\"Too many requests for this API key\"}}", T_BUSY, "Too many requests for this API key" },
    { 429, "[{\"error\":{\"code\":429,\"message\":\"You exceeded your current quota, please check your plan and billing details.\",\"status\":\"RESOURCE_EXHAUSTED\"}}]", T_CREDIT,
      "You exceeded your current quota, please check your plan and billing details." },
    { 429, "{\"error\":{\"code\":429,\"message\":\"Resource has been exhausted (e.g. check quota).\",\"status\":\"RESOURCE_EXHAUSTED\"}}", T_BUSY, "Resource has been exhausted (e.g. check quota)." },
    { 400, "{\"error\":{\"code\":400,\"message\":\"The input token count (1200000) exceeds the maximum number of tokens allowed (1048576).\",\"status\":\"INVALID_ARGUMENT\"}}", T_ROOM,
      "The input token count (1200000) exceeds the maximum number of tokens allowed (1048576)." },
    { 404, "{\"error\":{\"code\":404,\"message\":\"models/m-0 is not found for API version v1beta.\",\"status\":\"NOT_FOUND\"}}", T_MODEL, "models/m-0 is not found for API version v1beta." },
    /* servers at home: llama.cpp, Ollama, LM Studio and vLLM on what is longer than the model takes; errors without a frame (Mistral, older vLLMs) and FastAPI's "detail" */
    { 400, "{\"error\":{\"code\":400,\"message\":\"the request exceeds the available context size, try increasing it\",\"type\":\"exceed_context_size_error\"}}", T_ROOM, "the request exceeds the available context size, try increasing it" },
    { 400, "{\"error\":{\"message\":\"Trying to keep the first 5000 tokens when context the overflows. However, the model is loaded with context length of only 4096 tokens\"}}", T_ROOM,
      "Trying to keep the first 5000 tokens when context the overflows. However, the model is loaded with context length of only 4096 tokens" },
    { 400, "{\"error\":\"the prompt does not fit the context window\"}", T_ROOM, "the prompt does not fit the context window" },
    { 401, "{\"message\":\"Unauthorized\",\"request_id\":\"1\"}", T_KEY, "Unauthorized" },
    { 400, "{\"object\":\"error\",\"message\":\"The model `m-0` does not exist.\",\"type\":\"NotFoundError\",\"code\":\"model_not_found\"}", T_MODEL, "The model `m-0` does not exist." },
    { 403, "{\"detail\":\"Not authenticated\"}", T_KEY, "Not authenticated" },
    { 422, "{\"detail\":{\"message\":\"Invalid API key\"}}", T_KEY, "Invalid API key" },
    /* nothing to read */
    { 502, "<html><body>Bad Gateway</body></html>", T_DOWN, "" },
    { 400, "", T_REFUSED, "" },
    { 400, "{\"error\":{}}", T_REFUSED, "" },
};

int main(void)
{
    for (size_t i = 0; i < sizeof refusals / sizeof *refusals; i++) {
        const struct buf b = { .p = (char *)refusals[i].body, .n = strlen(refusals[i].body) };
        snprintf(fault_said, sizeof fault_said, "of the request before");
        enum trouble t = trouble_of(refusals[i].status, &b);
        if (t != refusals[i].t || strcmp(fault_said, refusals[i].said)) { fprintf(stderr, "refusal %zu: %s, said \"%s\"\n", i, troubles[t].id, fault_said); abort(); }
    }
    IS(trouble_of(500, &(struct buf){ 0 }), T_DOWN); SAID("");       /* no body at all */

    /* what a line says of itself (direct_wire.h): given up from here, busy with a call, an answer nobody understands; a refusal's body; plain words */
    struct fault f = { 0 };
    fault_is(&f, FAULT_CUT, "stopped"); IS(fault_trouble(&f), T_CUT);
    fault_is(&f, FAULT_ODD, "no audio in the answer"); IS(fault_trouble(&f), T_ODD); SAID("no audio in the answer");
    fault_is(&f, FAULT_BUSY, "I am in a call."); IS(fault_trouble(&f), T_HERE); SAID("I am in a call.");
    fault_is(&f, 401, "{\"error\":{\"message\":\"Incorrect API key provided\",\"code\":\"invalid_api_key\"}}"); IS(fault_trouble(&f), T_KEY); SAID("Incorrect API key provided");
    fault_is(&f, 429, "[{\"error\":{\"message\":\"You exceeded your current quota\"}}]"); IS(fault_trouble(&f), T_CREDIT);
    fault_is(&f, 400, "models/m-0 is not found for API version v1beta"); IS(fault_trouble(&f), T_MODEL);       /* (a WebSocket's last words) */
    fault_is(&f, 404, "no such thing"); IS(fault_trouble(&f), T_MODEL); SAID("no such thing");
    fault_is(&f, 400, "bad"); snprintf(f.code, sizeof f.code, "rate_limit_exceeded"); IS(fault_trouble(&f), T_BUSY); f.code[0] = 0;
    fault_is(&f, 0, "no route to host"); IS(fault_trouble(&f), T_REACH); SAID("no route to host");
    fault_is(&f, 0, "too slow: 30 s"); IS(fault_trouble(&f), T_SLOW);
    fault_is(&f, 0, "its certificate is not valid yet"); IS(fault_trouble(&f), T_CERT);
    synced = 0; IS(fault_trouble(&f), T_CLOCK); synced = 1;      /* by a clock that nobody has set no certificate is valid */
    memset(f.said, 'x', sizeof f.said - 1); f.said[sizeof f.said - 1] = 0; f.status = 500; IS(fault_trouble(&f), T_DOWN);      /* longer than `fault_said` */
    if (strlen(fault_said) != sizeof fault_said - 1) abort();

    /* for a request: the whole body when there is one, else what the fault has; the service's words go to the log only as private ones */
    fault_is(&f, 429, "cut off he");
    const char *whole = "{\"error\":{\"message\":\"Rate limit reached\",\"code\":\"rate_limit_exceeded\"}}";
    logged[0] = 0; IS(failed_with("m-1", &f, &(struct buf){ .p = (char *)whole, .n = strlen(whole) }), T_BUSY); SAID("Rate limit reached");
    if (strcmp(logged, "direct: m-1 said: Rate limit reached")) abort();
    logged[0] = 0; IS(failed_with("m-1", &f, NULL), T_BUSY); SAID("cut off he");
    fault_is(&f, FAULT_CUT, ""); snprintf(fault_said, sizeof fault_said, "before"); logged[0] = 0; IS(failed_with("m-1", &f, NULL), T_CUT); SAID("");
    fault_is(&f, 0, "nobody there"); IS(failed_with("m-1", &f, &(struct buf){ .p = (char *)whole, .n = strlen(whole) }), T_REACH);
    if (logged[0]) abort();

    /* what a refusal is about, by its words: asked once more without that */
    static const struct { const char *words; int wants; } about[] = {
        { "Unsupported value: 'reasoning_effort' does not support 'minimal' with this model.", WANTS_NO_EFFORT },
        { "`thinking` is not supported by this model", WANTS_NO_EFFORT },
        { "m-1 does not support tools", WANTS_NO_TOOLS }, { "Tool choice is not available", WANTS_NO_TOOLS },
        { "Streaming is not supported", WANTS_NO_STREAM }, { "tools are not supported with stream=true", WANTS_NO_STREAM | WANTS_NO_TOOLS },
        { "upstream connect error or disconnect/reset before headers", 0 }, { "The upstream server does not stream", 0 },
        { "Invalid voice 'nobody'", WANTS_VOICE }, { "Unsupported language: tlh", WANTS_LANGUAGE },
        { "String too long. Expected a string with maximum length 4096.", WANTS_SHORTER }, { "at most 5000 CHARACTERS", WANTS_SHORTER },
        { "The server is overloaded", 0 }, { "", 0 },
    };
    for (size_t i = 0; i < sizeof about / sizeof *about; i++)
        if (fault_wants(about[i].words) != about[i].wants) { fprintf(stderr, "about %zu: %d\n", i, fault_wants(about[i].words)); abort(); }

    /* every kind has a word, and no two the same: state/direct-tried is read by them */
    for (int i = 0; i < T_KINDS; i++) {
        if (!troubles[i].id || !troubles[i].id[0] || strchr(troubles[i].id, ' ')) abort();
        for (int k = 0; k < i; k++) if (!strcmp(troubles[i].id, troubles[k].id)) abort();
    }
    puts("direct_fault: ok");
    return 0;
}
