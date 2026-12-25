# Direct mode

The Echo answers by itself: no Home Assistant, no PC. Amazon's microphone processing and wake word engine stay as they
are.

```
"Alexa, smart, why is the sky blue?"
   Echo: wake word, microphones, the end of the request
     -> speech to text                       (listen)
     -> the AI that "smart" names            (routes)
     -> text to speech                       (speak)
   Echo: speaker
```

It is a third way for `hassmic` to connect, beside ESPHome and Wyoming ([`proto_direct.c`](../src/hassmic/proto_direct.c)
behind `struct proto`, [`core.h`](../src/hassmic/core.h)).

## Settings: `direct.json`

`/data/local/hassmic/state/direct.json` on the Echo. It is read for every request, so a change needs no restart.

```json
{
  "listen": { "key": "OPENAI-KEY", "language": "en" },
  "speak":  { "key": "OPENAI-KEY", "voice": "alloy" },
  "routes": [
    { "title": "Claude Haiku", "names": [], "api": "anthropic",
      "key": "ANTHROPIC-KEY", "model": "claude-haiku-5-5" },
    { "title": "Claude Sonnet", "names": ["smart"], "api": "anthropic",
      "key": "ANTHROPIC-KEY", "model": "claude-sonnet-5-6" },
    { "title": "Gemini", "names": ["Paul"],
      "url": "https://generativelanguage.googleapis.com/v1beta/openai",
      "key": "GEMINI-KEY", "model": "A-GEMINI-MODEL" },
    { "title": "the workstation", "names": ["local"],
      "url": "http://192.168.1.20:11434/v1", "model": "A-LOCAL-MODEL" }
  ]
}
```

- **`routes`**: the AIs. The **first** one answers when no name is said. The names count only at the start of a request
  ("Alexa, ask Paul ..." works too), and may be several words. Adding an AI is adding an entry.
- **`api`**: `anthropic`, or `openai` (the default) for everything that speaks OpenAI's chat completions: OpenAI, Gemini,
  Ollama, LM Studio, vLLM.
- **`effort`**: how long the model thinks. `low` for Claude unless you say otherwise; for the others it is sent only when
  set.
- **`listen`, `speak`**: OpenAI's audio API at `url` (default OpenAI itself), `model`, `key`; `language` and `voice`.
- **`prompt`**: replaces the built-in instructions for spoken answers.

An AI that cannot be reached is said aloud ("Sorry, I can't reach the workstation right now").

## What leaves the Echo

- Audio goes to the `listen` service, only after the wake word or the button, and only when somebody spoke.
- The words go to the AI that was named. The last six questions and answers of five minutes go along, whichever AI
  answered them. They are kept in memory only.
- Each key goes only to its own entry's address, and is never logged. The file holds the keys readable for the Echo's
  root and `hassmic`: whoever gets a root shell on the Echo has them.

## Switching it on

`PROTO=direct` in [`hassmic.conf`](wiki/Advanced.md#hassmicconf), then a restart. `PROTO=esphome` goes back.

Keep **Online updates** off: they install the original project's builds, which have no direct mode.

## Tests

`tests/fake_direct.py` runs it on a PC against stand-ins of the services.
