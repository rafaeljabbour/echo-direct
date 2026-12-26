# Live conversations

Direct mode ([direct.md](direct.md)) takes turns: a request is recorded, turned into words, answered by an AI, and the
answer turned into speech. That is good for questions, and slow and stiff for talking. A live conversation sends the
room's sound to the AI all the time and plays what it says as it says it, so either side can speak at any moment and the
AI stops when it is talked over.

This is the design, for whoever changes it. How to use it is in [direct.md](direct.md#live-conversations).

## What can talk live

| AI | How | Live |
|---|---|---|
| Gemini | Gemini Live, `BidiGenerateContent` over a WebSocket | yes |
| OpenAI | Realtime, `/v1/realtime` over a WebSocket | yes |
| Claude | no API that takes and gives sound (Anthropic's API index and release notes, December 2026) | no, takes turns as before |

An AI that cannot, says so when asked for a conversation. What a fast Claude would need is [at the end](#later-claude).

Both providers have a newer interface as well (Google's Live Interactions API, OpenAI's GPT-Live sessions). They are not
used: the first serves one model so far, the second is made for WebRTC, and the two above are documented, current and
need nothing but a WebSocket.

## How it starts and ends

It starts in one of three ways, all set per AI on the AI page:

1. **By asking**: "Alexa, talk to Gemini", with or without "about black holes" after it. Always there once live is
   switched on for the AI. "Alexa, let's talk" takes the first AI that can.
2. **Always live**: every request that goes to this AI starts a conversation with that request as its first words.
3. **A wake word of its own**: with a second wake word on the Echo ("Computer"), that word leads straight to this AI.
   The request is not turned into words first: its sound goes to the AI as the start of the conversation. The exception:
   while a timer rings or music plays it is, so that "Computer, stop" stops that and opens no conversation.

The first is the one to learn, and costs nothing until it is said. The third is the fastest. One Echo listens for two
wake words at most, so only one AI can have its own.

It ends with

- the action button, at any time;
- "stop", or "Alexa, stop" ("hang up", "end call" and the other languages' words too: main.c's list for calls);
- the AI, when it was told goodbye or started music: a tool, `end_conversation`;
- nobody saying anything for 20 seconds;
- ten minutes, as a guard against a bill nobody notices;
- a new request (the wake word), which is then answered as usual;
- the provider closing the connection.

A timer that rings meanwhile comes first: "stop" or the button ends the ring, and the next one the conversation.

The Echo makes the sounds and shows the ring of a call, from the first moment the room is sent to the last.

## Parts

```
proto_direct.c   which AI, live or in turns; what the AI is told; faults said aloud and shown on the page
      | live_talk()
live.c           the conversation: threads, sound in and out, talking over, tools, ending
      | struct live_service
live_gemini.c    one provider's messages       live_openai.c    another's
      |
direct_wire.c    the connection (ws.c, tls.c) and its faults, shared with the voice for single answers        call.c    the microphone and the speaker        direct_tools.c, direct_mcp.c    the tools
```

**The sound path is a call's.** call.c already has what a conversation needs: the microphone with the Echo's own sound
taken out, a gate and a gain, a jitter buffer and the mixer's Voip stream, tuned on real Echos. A conversation is one
more owner of a call (`CALL_TALK`), beside Drop In, a phone and a plugin, with all that follows: one at a time, music
paused, the button and "stop" end it, muted microphones send silence. main.c only learns that owner's name, in the two
places where it hands the button and a hang-up to whoever has the call, and where a wake word gets its priority among
several Echos.

One thing differs from a call: call.c keeps an estimate of how loud the Echo's own sound comes back, and turns the
microphone down unless somebody is clearly louder. Left free, that estimate takes whoever talks over the AI for echo, and
they are never heard. In a conversation it has a cap (`TALK_CAP_DB`, `TALK_CAP_HFP_DB` in call.c). The values come from
measurements made for calls, and are the first thing to check on an Echo: too low a cap and the AI interrupts itself,
too high and it cannot be interrupted. `HASSMIC_DROPIN_TRACE` writes down what the gate does.

**A provider is one file**, `live_<id>.c`, that fills in this (live.h). Beside it, only its name goes into live.h, into the list in
live.c and into the Makefile. The settings page takes the services from the Echo; for one whose AI is new to it as well,
`DIR_SERVICE` in web/direct.js needs an entry.

| | |
|---|---|
| `id`, `called` | its name in the settings, and what people call it |
| `model`, `voice` | what is used when the settings say nothing |
| `voices`, `models` | for the page: the voices to choose from, and where the models are listed |
| `rate_in`, `rate_out` | what the microphone is sent as and the voice comes as, in Hz |
| `address`, `auth` | the path on the host, and the header with the key |
| `hello` | the first message: model, voice, instructions, tools |
| `audio`, `text` | a piece of the microphone, or something typed for the user, as a message |
| `event` | a message from the provider: calls live.c's `live_ready`, `live_voice`, `live_cut`, `live_heard`, `live_said`, `live_tool`, `live_leaving`, `live_failed` |
| `told` | what the tools answered |

It knows nothing of threads, sound devices or settings, and live.c nothing of any provider's messages.

**Tools are the ones direct mode has.** direct_tools.c and direct_mcp.c each keep one list; a style says how a list is
written (OpenAI's chat, Claude's, OpenAI Realtime's, Gemini's). `end_conversation` is on it for conversations only. A
provider may refuse a connected service's tool, and then the whole conversation: it is connected once more without
those, and they stay out until they change. **Test live** offers the same tools, so it finds the same trouble.

**One memory.** Direct mode keeps the last six questions and answers for five minutes. A conversation is told them in its
instructions, which every provider takes alike. When it ends, its own last six turns are added, from the
providers' transcripts, each with what the tools told for it: a question without an answer is left out, and of an answer that was talked over only about as
much as was heard is kept (the text is cut where the sound was, by proportion).

## The flow

1. The worker of proto_direct.c decides that a request goes live and calls `live_talk()`. It connects, says hello and
   waits until the provider is ready, ten seconds at most. The ring shows thinking; the button or a wake word gives up.
   A failure here is spoken like any other ("Gemini doesn't accept its key").
2. The call is claimed, its sound starts, and the run of the request ends. The worker is free again.
3. Microphone: call.c gives 20 ms at a time, already 16 kHz. They wait in a ring of two seconds (the oldest go when the
   network is slower than that) and leave as messages of 40 ms, at the provider's rate.
4. Answer: 24 kHz sound comes faster than it plays. It is brought to 16 kHz, waits in a queue that grows in pieces of two
   seconds, and goes to call.c about 100 ms ahead of the speaker. The connection is always read on, because "you are talked
   over" comes behind the sound. An answer of which five minutes wait already loses the rest.
5. Talked over: the provider hears it first and says so. The queue is emptied, and the Echo is silent about 150 ms after
   that message, however much was waiting: the 100 ms given to call.c and 40 ms in the mixer. How long the provider
   takes to notice comes on top.
   OpenAI is told how much was really heard, so that the AI does not think it said more; Gemini keeps count itself.
6. Tools run one after another on a thread of their own, so sound and interruptions go on meanwhile. Sixteen may wait, more
   are answered with an error. What an OpenAI answer that was broken off asked for is not done, and the answer after a tool
   is not asked for while the user speaks.
7. The end: sound off, the call given back, the connection closed, the threads joined, everything freed. A conversation
   cut off by a fault is followed by a sentence that says so.

## Threads and locks

While a conversation runs there are four threads: the reader of the connection, the sender of the microphone, the tools,
and the owner, which feeds the speaker, watches the clock and cleans up. Between conversations there is none.

One lock (`mu` in live.c) guards the conversation. Order: `core_lock`, or call.c's `tx_mu`, then `mu`; nothing is taken
under `mu`, and nobody calls the core or call.c, or sends or reads, while holding it. So `live_stop()` may be called
with any lock held: it leaves a mark and shuts the socket down, and the owner does the rest. A provider's own state (is an
answer under way?) has a small lock in its file, a leaf as well. The marks `stop` and `job_stop` are also read without the
lock, as `volatile int`, which is what http.h and ws.h take everywhere: making all of those atomic is a change of its own.

## Limits

| | |
|---|---|
| Memory during a conversation | 32 KB for each second of answer that waits, 9.6 MB at most (five minutes); 64 KB of microphone; the messages |
| Network | about 45 KB/s up (Gemini) or 65 KB/s (OpenAI), as long as it runs: base64 of plain samples |
| Gemini | a session with sound lasts 15 minutes, a connection about an hour; it warns with `goAway` |
| OpenAI | a session lasts 60 minutes |

The ten minutes above stay under all of them, so there is no code to resume a session.

## Keys and privacy

- The key is the one the AI already has, stored and handled as in direct mode: sealed on its way from the page, kept in
  a file for hassmic alone, never shown again, never logged. It travels in a header, not in the address (Google's
  examples put it there; its own libraries do not).
- The address comes from the AI's own: a key goes only to the host it was given for.
- While a conversation runs, all the room's sound goes to that provider, not just what follows the wake word. The ring is
  lit for as long as it does. The microphone button cuts it.
- What was said is in the log only as private words (the log setting of that name).

## What is tested, and what is not

The tests (`tests/fake_direct_live.py`) run hassmic on a PC against stand-ins of both providers, written from their
documentation. On 2026-12-25 it was tried on an Echo 2 in one home, with `gemini-live-1` and `gpt-realtime-2.1`, one short
conversation each. Both took the tools as declared, neither AI stopped itself by its own voice, and interrupting, "stop" and
the end after silence worked. Still open:

- the echo in a louder room, at a higher volume and on other models, the Shows above all: how loudly one has to talk over
  the AI (the caps above);
- the delay from the last word to the answer, and the processor's load;
- the other voices, and what a conversation costs. Gemini's tools are declared as `BLOCKING`, which its
  documentation allows for its models that do not think at length: another model may refuse them.

## Later: Claude

Claude cannot be a third `live_service`: there is no sound to exchange. It would need a pipeline under the same
live.c interface, a "provider" that is made of three services:

- **Speech to text that streams**, with its own detection of when somebody starts and stops. Without it, one waits for the
  whole recording as now.
- **Claude's answer streamed** (`"stream": true`), cut into sentences as they come, and each sentence sent on at once.
  The first sentence is what counts for the delay, so it should be short, with little or no thinking.
- **Text to speech that streams**, one request a sentence or one connection for all, in order.
- **Talking over it**: end the answer and the speech that are on their way, empty the ring, and write into the
  conversation only what was heard (sentences or milliseconds), as OpenAI's truncate does.
- **Tools** in the stream: speech before a tool call is spoken while the tool runs.

Three services in a row will stay slower than one that does it all: around a second to the first word where a live model
needs about half. The parts would also make turn by turn answers faster, which is a reason to start there.

## Credits

[saferayar](https://github.com/saferayar) wrote the first Gemini Live client for hassmic
([echo-dot-assist#439](https://github.com/Gamer92000/echo-dot-assist/pull/439), MIT): the way of extending ws.c with
headers, the second wake word as a way in, and much of what is known here about Gemini's messages come from it.
