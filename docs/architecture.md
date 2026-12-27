# Where Echo Direct ends and echo-dot-assist begins

Status: option D **decided** by the owner, 2026-12-26. The layers and the order are proposed. Nothing here is built yet
unless it says so.

Echo Direct is built on [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist) (its program is `hassmic`).
This page says which part belongs where, so that new work goes to the right place and their updates stay easy to take.

## The line

| | echo-dot-assist: the body | Echo Direct: the brain |
|---|---|---|
| Does | hears, speaks, shows | decides what to say and do |
| Has | unlock and install, microphones, wake word, speaker, light ring, screen, Bluetooth, Wi-Fi, updates, Music Assistant, the network between Echos, plugins | AI services, taking turns and live conversations, memory, tools, connections (MCP), routines, the AI page, the speech helper |

To place a change, ask: **would somebody who only uses Home Assistant want it?** Then it is the body's, and goes to
echo-dot-assist as a pull request first. Otherwise it is ours.

## Where we are

Measured at `ffe40ec`:

- echo-dot-assist's program is about 68,000 lines of C in 194 files.
- We added 34 files, about 6,500 lines with tests and docs. Nobody else edits those.
- We changed about 500 lines inside 25 of its code, page and script files. These are where an update can clash. The
  busiest, `main.c`, changed 28 times upstream between 1 and 25 December.
- Our files call about 30 of its `core_` functions directly, from five places.

So the brain is already mostly apart. What is missing is one agreed door between the two.

## Options

| | For | Against |
|---|---|---|
| **A. Plugin of echo-dot-assist** | no fork | not possible: its plugins may not answer requests (docs/plugins.md 4.9, the maintainer's decision) |
| **B. Go our own way**, stop merging | free to change anything | we would maintain eleven Echo models, the wake word, Bluetooth and the security of all of it alone |
| **C. A separate program** beside an unchanged `hassmic`, talking to it as Home Assistant does | works with any satellite of that kind | that link has no way in for the settings page, the ring's colours, radio, senses or the call sound path that live conversations use |
| **D. One program, one door** (chosen) | keeps everything that works, updates touch one file of ours, the brain can move later | the door has to be built and kept narrow |

## The design

The brain sits in the middle and knows nobody by name. Everything around it is plugged in behind a contract: a short
header that says what is needed, never how it is done.

```
     how people reach it                 what answers
     settings page, MCP server           Claude, OpenAI, Gemini, a server of your own
                 |                              |
                 |                         ai_service.h
                 v                              v
          +------------------ the brain ------------------+
          |  requests, live conversations, memory,        |
          |  routines, alarms, which AI and which tool    |
          +-----------------------------------------------+
                 |                              |
           brain_host.h                    brain_tool.h
                 v                              v
     the body: host_hassmic.c            its own tools, MCP connections
                 |
     hassmic (echo-dot-assist)
```

| Contract | Behind it | Today |
|---|---|---|
| **`brain_host.h`**, the body | hear a request, say this, show thinking, volume, timers, a two-way conversation, the other Echos: about 30 functions | our files call `hassmic` directly |
| **An AI, a voice** | one file for each interface | taking turns (`struct ai_way`, ai.h), live conversations (`struct live_service`, live.h) and speaking (`struct speech_way`, speech.h) have this |
| **`brain_tool.h`**, a tool | name, description, arguments, run | one list for every AI, but the Echo's own tools and MCP's are run by separate code |

### Rules

1. **One file knows `hassmic`:** `host_hassmic.c`. When echo-dot-assist changes, that is the file to mend.
2. **Ask what it can do, never who it is.** An AI says whether it can talk live, use tools or think longer; a body says
   whether it has a screen, a ring or neighbours. No `if (gemini)` in the brain.
3. **Say only what is true.** What a provider cannot do is switched off for it, not imitated.
4. **Keys stay at the edge.** The brain and the AIs never see the key of a connection.
5. **Every adapter passes the same tests.** A new provider runs the set the others pass, against answers recorded from the
   real service, with keys and private words taken out.
6. **Our code lives in one folder,** `src/brain/`, with plain helpers (HTTP, JSON, log, state files) as its only other
   includes. CI fails when a brain file includes one of `hassmic`'s headers, or a provider's file is named outside its list.
7. **The brain has a pretend body** for tests, so most of it is tested without `hassmic`.

Rules 2 to 5 are how [T3 Code](https://github.com/pingdotgg/t3code) (MIT) keeps many coding agents behind one app: contracts
in a package of their own, one package for each provider, declared abilities, shared contract tests and recorded answers.
The ideas carry over. The code does not: it is TypeScript on a computer, and this is C on an Echo with little memory.

## MCP, in both directions

**Out: the Echo uses other services** (built, `direct_mcp.c`). It already works as a gateway: the AI is given the tools, and
only the Echo holds the token. What is missing is signing in, for services without a fixed token.

**In: other programs use the Echo** (built, `direct_serve.c`). The Echo offers its own tools at `/mcp`: say something, set a timer, play,
announce. Claude Code, T3 Code or a script can use it. Off until switched on, with a token of its own, because
whoever has it can speak in the room. Two things are not on offer: Drop In, which would open the microphones, and the tools of the services
the Echo itself is connected to.

### Signing in to Google

Google runs MCP servers for Calendar and Gmail (`calendarmcp.googleapis.com/mcp/v1`, `gmailmcp.googleapis.com/mcp/v1`). Its rules
decide the shape of the rest:

- The sign-in for devices without a browser [does not cover](https://developers.google.com/identity/protocols/oauth2/limited-input-device)
  Calendar or Gmail.
- A sign-in cannot return to an address such as `http://192.168.1.20`: [only to localhost or a public
  name](https://developers.google.com/identity/protocols/oauth2/web-server).
- A Google project left in "Testing" [signs out after 7 days](https://developers.google.com/identity/protocols/oauth2).

So the sign-in happens **once, on any computer**: a small command opens Google in the browser, takes the answer on
localhost, and hands it sealed to the Echo. From then on the Echo renews it and talks to Google itself, and the computer can
be off. This is ordinary OAuth, so it serves other MCP services too.

To settle first: whether a personal project may leave "Testing" for these permissions without Google's review.

## Other bodies, such as Pinna

[Pinna](https://github.com/elsbrock/pinna) replaces the Echo's whole system, so an Echo runs Pinna or `hassmic`, never
both. It supports the Echo 2, Dot 2 and Dot 5, and already has its own mode without Home Assistant. It accepts an outside
agent as its brain, over an OpenAI-style API that carries text.

With the contracts in place, a second host file could serve that API from a computer. Live conversations would not work
through it, as only text passes. **Not planned until somebody wants it;** the contracts are worth having without it.

## Where the next features go

| Feature | Place | What exists |
|---|---|---|
| Only the closest Echo answers | body, switched on for direct mode | `arb.c`, in direct mode too; there Echos are paired with their buttons |
| Drop In | the same; starting one by voice is a tool of the brain | `dropin.c`, and `drop_in` in `direct_tools.c` |
| Echos that ask each other something: rooms, announcements, tools used in another room, one memory, the AI page's settings | brain | `direct_peers.c`: a sealed request from Echo to Echo, its key and the address from `arb.c`. Not the network's broadcast messages: those are short, and nobody knows whether they arrived |
| What is written, as it is said | brain | `direct_spoken.c`: text in, text out, for every AI and every voice. It also cuts off the first piece of a longer text, and says how much of a text that is still being written is final (`spoken_so_far()`): a long answer is said while the AI writes it |
| What the Echo says by itself, in the user's language | brain | `direct_own.c`: one list of English sentences as data, translated once by the usual AI. The language comes from the body: `core_speech_locale()`, unless one is set for listening |
| Words on the Show's screen | brain, through the door | `screen_words()`, called by direct mode too; not for live conversations |
| Touch buttons for lights and scenes | drawing in the body, contents from the brain | touch works; no screen of this kind yet |
| Music on several Echos | nothing to build | Music Assistant groups |
| Routines | brain | at a time, once or again and again: `direct_plans.c`, a row for each kind; by a phrase: something remembered (`direct_notes.c`), which the AI acts on by itself; not yet by what the Echo senses |
| Memory | brain | facts that go with every question, asked for or noticed: `direct_notes.c`, `learn()` in `proto_direct.c`; past conversations, looked up by a tool: `direct_past.c`. Notes are the same on all paired Echos: `direct_shared.c` keeps such a set and `direct_peers.c` compares it, the later state of a text counts; past conversations stay where they were, and a look-up asks all |
| Lists | brain | `direct_lists.c`: one more set of `direct_shared.c`, the same on all paired Echos. Another thing to share is a line in the table of `direct_peers.c` |
| Texts to the phone, and its ring | brain | `direct_phone.c`: one address, for the AIs, the senses and the page. ntfy alone, no contract for several services: it needs neither an account nor another computer. In homes with Home Assistant its own app is the usual one (528,000 of 615,000 installations that report their integrations, against 2,500 with ntfy and 5,000 with Pushover, [December 2026](https://analytics.home-assistant.io)), and that is reached through the connection to Home Assistant. A second service would be another `phone_send` |
| Calendars, to read | brain | `direct_calendar.c`, by their secret address, and `ical.c`, which reads the format and knows nothing of the network |
| Radio, podcasts, sleep sounds | brain | one player, `direct_player.c`: a list, fetching, playing, the button, the quiet while the Echo speaks. What to play comes from a source behind `struct tune_source`: `direct_radio.c` (stations, live) and `direct_podcast.c` (files, with a place and an end); `direct_noise.c` fetches nothing, its sounds are made (`make`). The sleep timer is the body's: `duck.c` has the gain that every music source asks for, `main.c` the pause at its end. The podcasts' directory is a row of data: another one with an answer of that shape is a changed row |
| Music by name | brain | `direct_music.c`: which answer is the one that was asked for, which rooms, and whether it came to pass. `mass.c` has the one connection to Music Assistant, for the Show's screen and for this; the sound comes over Sendspin. A connected service's tool for the same thing is left out by a column of the list in `direct_tools.c` |
| Writing to a calendar, Gmail: connections that need a sign-in | brain | fixed tokens only |
| The Echo's own MCP server | brain | `direct_serve.c`; which tools are for programs only, or not for them, is a column of the list in `direct_tools.c` |

### Routines

**A routine is a request that is kept and asked of the AI later**, as if the user had just said it. It lies beside the reminders, with the
same times, file and place in the queue of things to say; a reminder is read out, a routine is asked.

- **No steps to put together.** "Tell me the weather, then play the news" is the whole routine: the AI has the tools and does things in
  order. Every new tool and every connected service works in routines at once. A builder with steps was planned first; it would have been a second,
  weaker language beside the user's own.
- **The price:** it needs an AI and costs one question. When the AI is down, the Echo says so and what was planned.
- **Open:** other things that start one, such as a phrase ("good morning") or movement. They are new ways into the same request.

## Releases

**One release, with both parts in it.** An Echo runs one program, and our part does nothing without the other. So a release
says which echo-dot-assist it is built on, and its notes keep the two apart: "new in Echo Direct" and "new from
echo-dot-assist". `main` makes betas; the `release` branch makes the release that Echos are offered.

A second download becomes useful on the day the brain runs without `hassmic`, for example on a computer for Pinna.

## Order

1. Release what is agreed: live conversations, the setup fix, echo-dot-assist's fixes and the test fixes.
2. The contracts, in steps that each change nothing for the user: the folder and `brain_host.h`, then `ai_service.h`, then
   `brain_tool.h`, each with its check in CI. A beta on both Echos, then a release.
3. Several Echos: closest one answers, Drop In, announcements (done). The Show: words on the screen (done).
4. Routines (done for times), and a voice for each AI (done).
5. The Echo's own MCP server (done), sign-in for connections, touch buttons.
