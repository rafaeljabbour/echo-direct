# Live conversations inside

For whoever changes it. How to use it: [Live conversations](direct.md#live-conversations).

The room's sound goes to the AI all the time, and what it says is played as it says it. Either side can speak at any moment, and the AI stops when it is talked over.

| AI | How |
|---|---|
| Gemini | Gemini Live, `BidiGenerateContent` over a WebSocket |
| OpenAI | Realtime, `/v1/realtime` over a WebSocket |
| Claude | not possible: no API that takes and gives sound (December 2026) |

Both providers have a newer interface too (Google's Live Interactions API, OpenAI's GPT-Live sessions). They are not used: the first serves one model so far, the second is made for
WebRTC, and the two above need nothing but a WebSocket.

## How it starts and ends

It starts by asking for it in any words, with every request to that AI (**Always**), or with a second wake word of its own. That word's request is not turned
into words first: its sound begins the conversation. While a timer rings or music plays it is, so that "Computer, stop" stops that and opens no conversation.

Asking is a tool of the AI in turns, `start_conversation` ([`direct_tools.c`](../src/hassmic/direct_tools.c)), so no phrase of any language is in the code. It is offered while an AI has **Talk live** on, with the titles and names of
those that have, and only for a question that somebody asks: not for a routine, another program or a conversation, and it is refused after text from outside. Nobody named: the AI that was asked, else the
first that can. When it was used, the AI is not asked again, and `answer()` (`proto_direct.c`) goes over into the conversation. With `topic` the user's own words are its beginning. An AI that takes no tools cannot start one.
It costs the AI's first answer: with pretend services that need 0.7, 1.0 and 1.2 s for that, the conversation opened 0.8, 1.0 and 1.3 s later than with a list of phrases in the code (from the last word: 1.9, 2.2 and 2.4 s, 1.15 before).

It ends with

- the button, "stop" ("hang up" and the other languages' words too: main.c's list for calls), or a new request;
- the AI's tool `end_conversation`, after a goodbye or when it started music;
- 20 seconds in which nobody says anything, or ten minutes, as a guard against a bill nobody notices;
- the provider closing the connection.

A timer that rings meanwhile comes first: "stop" or the button ends the ring, and the next one the conversation.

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

**The sound path is a call's.** A conversation is one more owner of a call (`CALL_TALK`), beside Drop In, a phone and a plugin, with all that follows: one at a time, music
paused, the button and "stop" end it, muted microphones send silence. main.c only learns that owner's name, where it hands on the button and a hang-up, and where a wake word gets
its priority among several Echos.

One thing differs: call.c estimates how loud the Echo's own sound comes back, and turns the microphone down unless somebody is clearly louder. Left free, that estimate takes whoever talks
over the AI for echo. In a conversation it has a cap (`TALK_CAP_DB`, `TALK_CAP_HFP_DB` in call.c), from measurements made for calls. It is the first thing to check on an Echo: too low and
the AI interrupts itself, too high and it cannot be interrupted. `HASSMIC_DROPIN_TRACE` writes down what the gate does.

**A provider is one file**, `live_<id>.c`, that fills in this (live.h). Beside it, its name goes into live.h, into the list in live.c and into the Makefile, and its entry in
[`catalog.json`](../catalog.json) gets a `live` with its models and voices ([Add a service](add-a-service.md)). It knows nothing of threads, sound devices or settings, and live.c nothing of any provider's messages.

| | |
|---|---|
| `id` | its name in the settings |
| `rate_in`, `rate_out` | what the microphone is sent as and the voice comes as, in Hz |
| `address`, `auth` | the path on the host, and the header with the key |
| `hello` | the first message: model, voice, instructions, tools |
| `audio`, `text` | a piece of the microphone, or something typed for the user, as a message |
| `now` | adds how the speaker is to the conversation and asks for no answer. 0: not at this moment; it is tried again. Left out: the service cannot |
| `event` | a message from the provider: calls live.c's `live_ready`, `live_voice`, `live_cut`, `live_heard`, `live_said`, `live_tool`, `live_leaving`, `live_failed` |
| `told` | what the tools answered |

**Tools are the ones direct mode has**, each list written in the provider's style; `end_conversation` is there for conversations only. A provider may refuse a connected service's tool, and with it the whole
conversation: then it is connected once more without those, and they stay out until they change. **Test** offers the same tools, so it finds the same trouble.

**One memory.** A conversation is told direct mode's last questions and answers of half an hour in its instructions. When it ends, its own last six turns are added, from the
providers' transcripts, with what the tools told. A question without an answer is left out, and an answer that was talked over is cut about where the sound was.

## How the speaker is

An AI goes by its own words of before, and people use the buttons as well ([the same in turns](direct-inside.md)). A question here is sound, so nothing can be put beside it. Instead the line of `tools_now()`
goes into the conversation by itself: before the first words, and again when it is another one than the AI was told last. `tell_now()` in live.c looks twice a second, on the thread that sends the microphone, and not while a tool runs.
What the AI's own tool changed is told too: one short line, and no need to know who it was. How it is added is the provider's `now`:

| | |
|---|---|
| OpenAI | `conversation.item.create` with a message of the role `system`, meant for "smaller updates" at any point; an answer comes only with `response.create` ([reference](https://developers.openai.com/api/reference/resources/realtime/client-events), read 2026-12-27) |
| Gemini | `clientContent` with `turnComplete: false`, meant "to append background context without \[…\] triggering a turn" ([guide](https://ai.google.dev/gemini-api/docs/live-api/session-management#context-updates), read 2026-12-27). It "will interrupt any current model generation" ([reference](https://ai.google.dev/api/live)), so it waits from the user's first written words, or a tool's answer, to the end of the AI's turn |

Not used: new instructions in the middle (`session.update`, `contextUpdate`), since the same line in the instructions did not help in turns, and Gemini's `realtimeInput.text`, which is answered.

Gemini writes down what the user says a little after they said it. A change in just that moment, after the last word and before the first written one, could still break off an answer.

## The flow

1. The worker of proto_direct.c calls `live_talk()`. It connects, says hello and waits until the provider is ready, ten seconds at most. The button or a wake word gives up. A failure here is
   spoken like any other.
2. The call is claimed, its sound starts, and the run of the request ends. The worker is free again.
3. Microphone: call.c gives 20 ms at a time, already 16 kHz. They wait in a ring of two seconds (the oldest go when the network is slower than that) and leave as messages of 40 ms, at the provider's rate.
4. Answer: 24 kHz sound comes faster than it plays. It is brought to 16 kHz and to the speed that is set (`direct_speed.h`), waits in a queue, and goes to call.c about 100 ms ahead of the speaker. The connection is always read on, because "you are talked
   over" comes behind the sound. An answer of which five minutes wait already loses the rest.
5. Talked over: the provider hears it first and says so. The queue is emptied, and the Echo is silent about 150 ms after that message. OpenAI is told how much was really heard, so that the AI does
   not think it said more, in its own seconds whatever the speed; Gemini keeps count itself, and knows nothing of a speed.
6. Tools run one after another on a thread of their own. Sixteen may wait, more are answered with an error. What an OpenAI answer that was broken off asked for is not done, and the answer after a tool is
   not asked for while the user speaks.
7. The end: sound off, the call given back, the connection closed, the threads joined, everything freed. A conversation cut off by a fault is followed by a sentence that says so.

## Threads and locks

Four threads while a conversation runs: the reader of the connection, the sender of the microphone, the tools, and the owner, which feeds the speaker, watches the clock and cleans up. Between conversations there is none.

One lock (`mu` in live.c) guards the conversation. Order: `core_lock`, or call.c's `tx_mu`, then `mu`; nothing is taken under `mu`, and nobody calls the core or call.c, or sends or reads, while holding it.
So `live_stop()` may be called with any lock held: it leaves a mark and shuts the socket down, and the owner does the rest. A provider's own state has a small lock in its file, a leaf as well. The marks
`stop` and `job_stop` are also read without the lock, as `volatile int`, which is what http.h and ws.h take everywhere.

## Limits

| | |
|---|---|
| Memory during a conversation | 32 KB for each second of answer that waits, 9.6 MB at most (five minutes); 64 KB of microphone; the messages |
| Network | about 45 KB/s up (Gemini) or 65 KB/s (OpenAI): base64 of plain samples |
| Gemini | a session with sound lasts 15 minutes, a connection about an hour; it warns with `goAway` |
| OpenAI | a session lasts 60 minutes |

The ten minutes stay under all of them, so there is no code to resume a session.

## Keys and privacy

- The key is the AI's own, handled [as in direct mode](direct.md#what-leaves-the-echo). It travels in a header, not in the address, and only to the host it was given for.
- While a conversation runs, all the room's sound goes to that provider. The ring is lit for as long as it does. The microphone button cuts it.
- What was said is in the log only as private words (the log setting of that name).

## What is tested, and what is not

`tests/fake_direct_live.py` runs hassmic on a PC against stand-ins of both providers, written from their documentation. On 2026-12-25 it was tried on an Echo 2 in one home, with
`gemini-live-1` and `gpt-realtime-2.1`, one short conversation each: both took the tools, neither AI stopped itself by its own voice, and interrupting, "stop" and the end after silence worked. Still open:

- the echo in a louder room, at a higher volume and on other models, the Shows above all (the caps above);
- the delay from the last word to the answer, and the processor's load;
- the other voices, and what a conversation costs;
- how the speaker is, with the real services: that they take the line, stay silent, and go by it;
- Gemini's tools are declared as `BLOCKING`, which its documentation allows for its models that do not think at length: another model may refuse them.

## Later: Claude

Claude cannot be a `live_service`: there is no sound to exchange. It would need three services in a row behind the same interface: speech to text that streams and notices when somebody stops, Claude's answer
streamed and cut into sentences, and text to speech that streams. Talking over it ends all three and keeps only what was heard. That stays slower than one that does it all: around a second to the first word, where a live model needs
about half.

## Credits

[saferayar](https://github.com/saferayar) wrote the first Gemini Live client for hassmic
([echo-dot-assist#439](https://github.com/Gamer92000/echo-dot-assist/pull/439), MIT): the way of extending ws.c with
headers, the second wake word as a way in, and much of what is known here about Gemini's messages come from it.
