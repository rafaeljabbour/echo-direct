# Add a service

A service hears, thinks, speaks or talks live. What there is to know of it is an entry in [`catalog.json`](../catalog.json). The Echo and its
settings page read it there, and no other place knows a service's address. Code is needed only for a service that speaks a language of its own.

## One that speaks OpenAI's: only data

Most do: OpenRouter, Groq, Mistral, xAI, DeepSeek and Together are nothing but such an entry.

```json
"groq": {
  "name": "Groq", "title": "Groq", "names": "groq", "api": "openai", "url": "https://api.groq.com/openai/v1", "effort": "low", "more": true,
  "keys": "https://console.groq.com/keys", "list": "https://console.groq.com/docs/models",
  "note": "It runs open models very fast. Its free tier takes about one question a minute.",
  "think": { "model": "openai/gpt-oss-120b", "models": ["openai/gpt-oss-120b", "openai/gpt-oss-20b"] },
  "listen": { "model": "whisper-large-v3-turbo", "names": "prompt", "names_most": 100, "names_bytes": 400 }
}
```

| | |
|---|---|
| its id (`groq`) | small letters only |
| `name`, `title`, `names` | in the list of services; what a new AI of it is called; what one says to reach it |
| `api`, `url` | `openai` (Chat Completions) or `anthropic` (Messages), and the address before `/chat/completions` or `/messages` |
| `keys`, `list`, `note` | where a key is made, where its models are explained, what to know before making a key |
| `free` | its suggested model costs nothing at first |
| `effort` | how long its models think when nobody chose: `none`, `low`. Left out: the model's own |
| `more` | it is under "More services". Those without it are the few that the page suggests: leave them few |
| `think`, `listen`, `speak`, `live` | only what it does, each with the suggested `model` (and `models`), and `voice` and `voices`. `"voices": []`: the service lists them itself |
| `names`, `names_most`, `names_bytes` | in `listen`: the field that takes names which may be said (of the AIs and the lists), so that it hears them right, and how many. With `names_bytes` they are one text, no longer than that. Left out: it is told none |

`listen` needs `/audio/transcriptions`, `speak` needs `/audio/speech` with bare samples (`pcm`, 24 kHz). Leave out what it has in another form.

An Echo takes only names of models and voices from a newer `catalog.json`. A new service, or a new address, comes with the next version of the software: a
file from the internet can never send a key elsewhere.

## A voice with a language of its own: one file

Three things: the file, its row, its entry. This is a whole voice (`make unit-add_service` builds it from this page and lets it speak):

`src/hassmic/speech_example.c`

```c
#include "speech.h"

static int say(void *line, const struct speech_ask *a, const char *text, int (*data)(void *, const void *, size_t), void *arg, struct fault *f)
{
    static const char *const headers[] = { "Content-Type: application/json", NULL }; struct buf b = { 0 }, out = { 0 }; (void)line;
    puts_(&b, "{\"say\":"); put_json(&b, text); puts_(&b, "}");
    int rc = wire_post(&(struct post){ .base = a->base, .path = "/say", .auth = "x-key: %s", .key = a->key, .headers = headers, .connect_s = a->connect_s,
                                       .low_s = a->silent_s, .stop = a->stop, .data = data, .arg = arg }, &b, &out, f);
    buf_free(&b); buf_free(&out);
    return rc;
}
const struct speech_way speech_example = { .id = "example", .say = say };
```

Its row in [`speech.c`](../src/hassmic/speech.c), before the last one, and its name in the `extern` above:

```c
    { .id = "example", .way = &speech_example, .most = 4000 },
```

Its entry in `catalog.json`:

```json
"example": {
  "name": "Example", "url": "https://api.example.com/v1", "more": true, "keys": "https://example.com/keys", "list": "https://example.com/voices",
  "speak": { "model": "voice-1", "voice": "ada", "voices": ["ada", "ben"] }
}
```

- `say` hands on the sound as it comes: 16 bit, mono, 24 kHz, at its normal speed (the Echo makes another one itself). Everything else is done for it: pieces of a long answer, the
  connection made ahead, being interrupted, a second service, another voice or model where the service does not have the one that is set.
- An error is a status and words in `struct fault`. The Echo reads OpenAI's form; for another one, translate it as
  [`speech_elevenlabs.c`](../src/hassmic/speech_elevenlabs.c) does: 401 a wrong key, 402 no credit, 404 no such model, 400 with "voice" no such voice.
- To hear as well, add a function (`speech_hear`, `.hear`): with `speech_form()` it is two lines. It finds the names that may be said in what it is asked (`name`), as many as its entry allows. To list its models and voices, add `.list`. ElevenLabs has both.

**An AI** with a language of its own is a file as well, `ai_<way>.c` with a row in [`ai.c`](../src/hassmic/ai.c) ([`ai.h`](../src/hassmic/ai.h) says
what it does), and **live conversations** are `live_<id>.c` ([live.md](live.md)).

## Try it

- `HASSMIC_<ID>` is another address for a service, for a stand-in: `HASSMIC_GROQ=http://127.0.0.1:8000/v1`. Copy a scene of
  `tests/fake_direct_ai.py` (`data`) or `tests/fake_direct_speak.py` (`elevenlabs`), and let it answer as the service's documentation says.
- `make unit-catalog` checks the entry, and that no model or address is in the code.
- With a real key: **Test** on the AI page. The log then says how long the voice took ("the first sound ... the voice N ms").
