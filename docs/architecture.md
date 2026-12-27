# Where Echo Direct ends and echo-dot-assist begins

Status: option D **decided** by the owner, 2026-12-26, and built as far as "Today" and "What exists" below say.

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

- **Our files** are the ones named `direct*`, `live*`, `ai*` and `speech*` in `src/hassmic` and `web`, with `proto_direct.c` and a few
  helpers. Nobody else edits those.
- **Their files that we changed** are where an update can clash: `git diff --stat --diff-filter=M upstream/main` lists them. The most is in
  `http.c`, `main.c`, `web.c` and `settings.c`.
- **What the two call of each other** is written down, function by function, in [seam.txt](seam.txt). `tools/seam.py` makes that list
  from the code, so it is always true.

So the brain is already mostly apart, and the door between the two is a list that everybody can read.

## Options

| | For | Against |
|---|---|---|
| **A. Plugin of echo-dot-assist** | no fork | not possible: its plugins may not answer requests (docs/plugins.md 4.9, the maintainer's decision) |
| **B. Go our own way**, stop merging | free to change anything | we would maintain eleven Echo models, the wake word, Bluetooth and the security of all of it alone |
| **C. A separate program** beside an unchanged `hassmic`, talking to it as Home Assistant does | works with any satellite of that kind | that link has no way in for the settings page, the ring's colours, radio, senses or the call sound path that live conversations use |
| **D. One program, one door** (chosen) | keeps everything that works, what an update can break is known | the door has to be kept narrow |

## The design

The brain sits in the middle and knows nobody by name. Everything around it is plugged in behind a contract: a short
header that says what is needed, never how it is done. The body's is its own headers, and the list of what we use of them.

```
     how people reach it                 what answers
     settings page, MCP server           Claude, OpenAI, Gemini, a server of your own
                 |                              |
                 |                   ai.h, live.h, speech.h
                 v                              v
          +------------------ the brain ------------------+
          |  requests, live conversations, memory,        |
          |  routines, alarms, which AI and which tool    |
          +-----------------------------------------------+
                 |                              |
             seam.txt                     direct_tools.h
                 v                              v
     the body: hassmic                   its own tools, MCP connections
     (echo-dot-assist)
```

| Contract | Behind it | Today |
|---|---|---|
| **[seam.txt](seam.txt)**, the body | hear a request, say this, show thinking, volume, timers, a two-way conversation, the other Echos | our files call `hassmic` directly, and the list says which function from where |
| **An AI, a voice** | one file for each interface | taking turns (`struct ai_way`, ai.h), live conversations (`struct live_service`, live.h) and speaking (`struct speech_way`, speech.h) have this |
| **A tool** | name, description, arguments, run | one list for every AI and program (direct_tools.c); `tools_run` runs it and MCP's. One that only does something says when it did just that, so that the AI need not be asked again |

### Rules

1. **What we call of `hassmic` is a list,** and so is what it calls of ours: [seam.txt](seam.txt), held to the code by CI and `make unit`.
   A new call is a line in a commit that somebody reads; when echo-dot-assist changes, the list says what to look at. A file of our own that
   passes every call on would hide nothing: a function of theirs that is renamed already fails to compile.
2. **Ask what it can do, never who it is.** An AI says whether it can talk live, use tools or think longer; a body says
   whether it has a screen, a ring or neighbours. No `if (gemini)` in the brain.
3. **Say only what is true.** What a provider cannot do is switched off for it, not imitated.
4. **Keys stay at the edge.** The brain and the AIs never see the key of a connection.
5. **Every adapter passes the same tests.** A new provider runs the set the others pass, against answers recorded from the
   real service, with keys and private words taken out.
6. **Two lists only get shorter,** also in seam.txt: our files that call `main.c`, and our files that all reach each other, so that none
   of them can be tested without the rest. CI fails when a file joins either. One that has to is added by hand, with the reason in the commit.
7. **The brain has a pretend body** for tests, so most of it is tested without `hassmic`.

Rules 2 to 5 are how [T3 Code](https://github.com/pingdotgg/t3code) (MIT) keeps many coding agents behind one app: contracts
in a package of their own, one package for each provider, declared abilities, shared contract tests and recorded answers.
The ideas carry over. The code does not: it is TypeScript on a computer, and this is C on an Echo with little memory.

## The middle of direct mode, file by file

One request passes through these. Each header says in a line or two what its file does and which rule its state has.

| File | Does | Its state, and the rule for it |
|---|---|---|
| `proto_direct.c` | the run: what the body asks, as jobs for one worker; the live glue, learning, the Echo's own sentences | `run_gen`, the job, the microphone's sound: `core_lock`. `direct_run.h` declares what the others need of it |
| `direct_ask.c` | one question: sound to words, words to an answer, an answer to sound, each with its second try | none of a question but thread-locals of the thread that asks (`question_end`, `stopper`, `ask_hurry`); what a model does not take: `note_lock` |
| `direct_reply.c` | says a text through the speaker while it is written, and knows what was heard | one `struct telling` a reply, its caller's; the worker's |
| `direct_talk.c` | what was said lately, and what waits to be learned; `talk_may()`, the one rule for where a turn may go | the turns: `turn_lock` |
| `direct_health.c` | what is known of each service: how it did last, which comes first, what it is called now | `tried_lock` and `note_lock`, each held for one small step; `state/direct-tried` |
| `direct_conf.c` | what the settings say, and whether this start is in direct mode | this thread's copy of `direct.json` (`conf`): no lock, never shared |
| `direct_fault.c` | why there was no answer, and what a refusal's words are about (`fault_wants`) | one table; the service's own words in the thread-local `fault_said` |
| `direct_kept.c` | what is said when no voice can: four of the Echo's sentences as sound, made by a voice that is handed to it | what each file was made by: its own lock; `state/direct-kept-*` |
| `direct_page.c` | all that the settings page asks: a table with a row for each path (`rows`: what it shows, what may be asked of it), and the status. A new card is a row there and a `web/direct_*.js` (how: at the top of `web/direct.js`), nothing in `web.c`, which has the login, opens what is sealed and answers for all of them | nothing |
| `direct_save.c` | the save: from the page, another Echo, or a program that connects itself (`direct_serve.c`) | `save_lock` |
| `direct_try.c` | the Tests of the services, asked for or after a save | their queue (`tried_lock`) and thread |
| `direct_wire.c`, `direct_events.c`, `direct_buf.c`, `direct_limit.h` | what goes over the line to a service; an answer that comes as events; text that grows; patience and the clock | the open lines: their own lock |

## Threads and locks today

What runs at the same time in direct mode, as read in December 2026. Whoever moves this code has to keep this, or change
it on purpose.

| Thread | Lives | Does |
|---|---|---|
| **the worker** (`proto_direct.c`) | always | one request at a time, from the first word to the last sound; also what the Echo says by itself (reminders, routines, timers' names). The only thread that keeps the settings loaded |
| the ear (`listening`, `direct_reply.c`) | one spoken answer | hears the stop word while the Echo speaks; joined before the worker goes on |
| the request beside (`ai_along`) | one answer | reads the AI's answer while it is still being written, so that its first sentence can be spoken meanwhile; joined |
| own words (`own_thread`) | minutes, detached | translates the Echo's own sentences; has a stop flag of its own |
| kept sound (`kept_thread`) | four short sentences, detached | has the voice say what the Echo says when no voice can, after the translation; the same stop flag |
| a page's Test (`try_thread`, `direct_try.c`) | one Test, detached | asks a service once, with settings it reads itself |
| timers (`watch`, `direct_plans.c`) | always | looks five times a second what is due; makes a timer's name ahead in a thread of its own |
| live: reader, sender, hands, owner (`live.c`) | one conversation | the hands run the tools, so a tool runs there and not on the worker |
| the realtime voice's reader (`speech_realtime.c`) | one connection | counted, with a stop flag of its own |
| other Echos (`direct_peers.c`) | one question or turn | read the rooms, hand a turn on, tell one Echo |
| MCP connections, radio and podcast, sensors' alerts | their own | each with a lock of its own |
| `hassmic`'s own: capture, playback, web | always | call `start`, `audio`, `end`, `stop` and `cancel` with `core_lock` held; the page and the program API come on web threads |

**Whose turn it is** is one number, `run_gen` (`proto_direct.c`), under `core_lock`: every new request and every stop makes it one more. What
comes back late (words heard early, a draft, an answer's sound, a color of the ring) carries the number it began with
and is dropped when the number has moved on. Stopping is a flag: every stop sets it, the worker clears it when it takes
the next piece of work up, and the end of a request leaves it clear only while the words heard at a pause still stand.

**Locks, in the order they may be taken:**

- `items_lock` (timers) before `core_lock`, never the other way.
- `save_lock` (a save, `direct_save.c`) before `core_lock`, and before the small locks below.
- `core_lock` before `turn_lock` (the conversation's turns, `direct_talk.c`: nobody else takes it), and before a live conversation's `mu`.
- `turn_lock` before the lock of the notes that all Echos share.
- Held for one small step, with no other lock taken inside: `note_lock` (which service is down, which voice is gone,
  spare connections), `tried_lock` (the Tests' results; both in `direct_health.c`), and the locks of other Echos, MCP, radio, usage, the past
  questions and the sensors.
- Nothing that waits for the network runs with `core_lock` held. A live conversation sends outside `mu`; MCP's lock is
  never held while a service is asked.

**What a fault taught each time:**

1. **Settings belong to the thread that read them.** They are thread-local (`conf`, `direct_conf.h`), and only the worker has them all the time.
   A function that a tool can reach also runs on a live conversation's hands and on a web thread: it reads the settings
   itself, or it sees none.
2. **A number is not the thing.** A timer's or note's number is given again once it is free. After anything that takes
   time (an AI's answer, a sentence said), look again whether the number still means the same thing before changing it.
3. **What is remembered about a service names that service.** "Down", "takes less text", "this voice is gone" are kept
   with the address they were learned from, so the next service starts clean.
4. **What `hassmic` remembers from the run before is still there.** The wake word said last stays known after the
   button; ask what began this run, not what is stored.
5. **A length of time is counted from the Echo's start,** which nobody corrects. The time of day is for what was set
   for a time of day.
6. **State files are written whole:** to a new file, to flash, then renamed. A power cut leaves the old file or the new.

## MCP, in both directions

**Out: the Echo uses other services** (built, `direct_mcp.c`). It already works as a gateway: the AI is given the tools, and
only the Echo holds the token. What is missing is signing in, for services without a fixed token.

**A service that cannot be reached, but reaches the Echo** (built, `direct_held.c`): a program on a computer behind a firewall, such as
the desk of the coding agents. It waits at `/mcp` for what is asked of it, and answers with a request of its own. It is a transport
behind `direct_mcp.c`: its connection has an address that begins with `held:`, and nothing else knows. Such a program does what the
Echo's answers say, so it sends no token: both sides prove a shared key with every request and answer (`direct_serve.c`).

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

With the contracts in place, a second body could serve that API from a computer. Live conversations would not work
through it, as only text passes. **Not planned until somebody wants it;** the contracts are worth having without it.

## Where the next features go

| Feature | Place | What exists |
|---|---|---|
| Only the closest Echo answers | body, switched on for direct mode | `arb.c`, in direct mode too; there Echos are paired with their buttons |
| Drop In | the same; starting one by voice is a tool of the brain | `dropin.c`, and `drop_in` in `direct_tools.c` |
| Echos that ask each other something: rooms, announcements, tools used in another room, one memory, the AI page's settings | brain | `direct_peers.c`: a sealed request from Echo to Echo, its key and the address from `arb.c`. Not the network's broadcast messages: those are short, and nobody knows whether they arrived |
| What is written, as it is said | brain | `direct_spoken.c`: text in, text out, for every AI and every voice. It also cuts off the first piece of a longer text, and says how much of a text that is still being written is final (`spoken_so_far()`): a long answer is said while the AI writes it |
| What the Echo says by itself, in the user's language | brain | `direct_own.c`: one list of English sentences as data, translated once by the usual AI. The language is the household's (`language` in the settings, which the page's browser gives once: `direct_save.c`), else the one for listening, else the body's `core_speech_locale()`. The body gets the household's back for the screen and the wake word (`core_household()`) |
| Words on the Show's screen | brain, through the door | `screen_words()`, called by direct mode too, and `screen_words_at()`: how far the voice is; not for live conversations |
| A card on the Show's screen | brain, through the door | `screen_card()`: a title, something big, rows. The tool that found it makes it, never the AI, and does not know whether there is a screen. For a connected service `direct_mcp.c` makes it, of any result whose `structuredContent` is a small table: nothing there knows which service it is |
| The next alarm on the Show's clock | brain, through the door | `screen_alarm()`: only a time, told by `direct_plans.c`. The screen writes it in its own way and does not know what a plan is |
| What waits and works at a connected program, beside the alarm | brain, through the door | `screen_note()`: a few words that stand out and a few that do not. `direct_now.c` makes them of the names that a program tells when they change, and only while that program waits at the Echo |
| Touch buttons for lights and scenes | drawing in the body, contents from the brain | touch works; no screen of this kind yet |
| Music on several Echos | nothing to build | Music Assistant groups |
| Routines | brain | at a time, once or again and again: `direct_plans.c`, a row for each kind; by a phrase: something remembered (`direct_notes.c`), which the AI acts on by itself; not yet by what the Echo senses |
| Memory | brain | facts that go with every question, asked for or noticed: `direct_notes.c`, `learn()` in `proto_direct.c`; past conversations, looked up by a tool: `direct_past.c`, and beside them the last ten things the Echo said by itself, for a day, in memory only. Notes are the same on all paired Echos: `direct_shared.c` keeps such a set and `direct_peers.c` compares it, the later state of a text counts; past conversations stay where they were, and a look-up asks all |
| Lists | brain | `direct_lists.c`: one more set of `direct_shared.c`, the same on all paired Echos. Another thing to share is a line in the table of `direct_peers.c` |
| Texts to the phone, and its ring | brain | `direct_phone.c`: one address, for the AIs, the senses and the page. ntfy alone, no contract for several services: it needs neither an account nor another computer. In homes with Home Assistant its own app is the usual one (528,000 of 615,000 installations that report their integrations, against 2,500 with ntfy and 5,000 with Pushover, [December 2026](https://analytics.home-assistant.io)), and that is reached through the connection to Home Assistant. A second service would be another `phone_send` |
| Calendars, to read | brain | `direct_calendar.c`, by their secret address, and `ical.c`, which reads the format and knows nothing of the network |
| Radio, podcasts, sleep sounds | brain | one player, `direct_player.c`: a list, fetching, playing, the button, the quiet while the Echo speaks. What to play comes from a source behind `struct tune_source`: `direct_radio.c` (stations, live) and `direct_podcast.c` (podcasts and books: files, with a place and an end; of a serial, the end begins the next); a station's list of short files (HLS) becomes one stream in `direct_hls.c`, and nothing above it knows; `direct_noise.c` fetches nothing, its sounds are made (`make`). The sleep timer is the body's: `duck.c` has the gain that every music source asks for, `main.c` the pause at its end. The podcasts' directory is a row of data: another one with an answer of that shape is a changed row |
| How fast all that is spoken is heard | brain | made on the Echo, so it is one behavior for every service, voice and podcast: `direct_speed.c` has the number, which each Echo has for itself, `direct_stretch.c` makes the sound and knows nothing else. Who has sound hands it through: `direct_reply.c`, `direct_player.c` for files, `live.c`; a voice service is never asked for a speed |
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
- **Its steps are the AI's tool calls**, and `carry_out` (`proto_direct.c`) is the one place that knows how each ended (`tools_steps`). The AI tells what failed, since only it knows what a step was for. The
  Echo has a sentence of its own where the AI has none. What nobody was told yet stays in `direct_plans.c` as `unsaid`, and is said once there is a voice and no Do not disturb.
- **Open:** other things that start one, such as a phrase ("good morning") or movement. They are new ways into the same request.

## Releases

**One release, with both parts in it.** An Echo runs one program, and our part does nothing without the other. So a release
says which echo-dot-assist it is built on, and its notes keep the two apart: "new in Echo Direct" and "new from
echo-dot-assist". `main` makes betas; the `release` branch makes the release that Echos are offered.

A second download becomes useful on the day the brain runs without `hassmic`, for example on a computer for Pinna.

## Order

1. Release what is agreed: live conversations, the setup fix, echo-dot-assist's fixes and the test fixes.
2. The contracts, in steps that each change nothing for the user: the list of what we call of the body (done), our files out of each
   other's way (seven still need each other: seam.txt), then an AI's and a tool's (done). A beta on both Echos, then a release.
3. Several Echos: closest one answers, Drop In, announcements (done). The Show: words on the screen (done).
4. Routines (done for times), and a voice for each AI (done).
5. The Echo's own MCP server (done), sign-in for connections, touch buttons.
