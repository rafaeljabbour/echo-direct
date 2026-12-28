# Direct mode inside

For whoever changes it. How to use it: [Direct mode](direct.md).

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

## Which file does what

| | |
|---|---|
| The tools: the list, and the small ones | [`direct_tools.c`](../src/hassmic/direct_tools.c) |
| The weather | [`direct_weather.c`](../src/hassmic/direct_weather.c) |
| What has a time: timers, alarms, reminders, routines | [`direct_plans.c`](../src/hassmic/direct_plans.c), [`direct_repeat.c`](../src/hassmic/direct_repeat.c) (how it comes again: a part of the calendars' RRULE) |
| Lists, memory, past conversations | [`direct_lists.c`](../src/hassmic/direct_lists.c), [`direct_notes.c`](../src/hassmic/direct_notes.c), [`direct_past.c`](../src/hassmic/direct_past.c) |
| Texts to the phone | [`direct_phone.c`](../src/hassmic/direct_phone.c) |
| Other Echos | [`direct_peers.c`](../src/hassmic/direct_peers.c) |
| Radio, podcasts, sleep sounds, Music Assistant | [`direct_radio.c`](../src/hassmic/direct_radio.c), [`direct_podcast.c`](../src/hassmic/direct_podcast.c), [`direct_noise.c`](../src/hassmic/direct_noise.c), [`direct_music.c`](../src/hassmic/direct_music.c) |
| How fast all of it is spoken | [`direct_speed.c`](../src/hassmic/direct_speed.c) (the setting), [`direct_stretch.c`](../src/hassmic/direct_stretch.c) (the sound) |
| Connections and calendars | [`direct_mcp.c`](../src/hassmic/direct_mcp.c), [`direct_calendar.c`](../src/hassmic/direct_calendar.c) |
| Other programs | [`direct_serve.c`](../src/hassmic/direct_serve.c), and those that lend tools of their own: [`direct_held.c`](../src/hassmic/direct_held.c), [`direct_now.c`](../src/hassmic/direct_now.c) |
| Live conversations | [live.md](live.md) |

## Settings and state

The page writes `/data/local/hassmic/state/direct.json`, read again for every request, and `state/connect` for the mode,
which goes over `PROTO` in [`hassmic.conf`](wiki/Advanced.md#hassmicconf). Keys are in it by address (`keys`), one that is
only one entry's with a label both have (`own`), and a connection's token with the connection. `rev` changes with every save. In files from before 2026-12-26 each entry had its own key: they are read as they are, and written the
new way with the next save. `state/direct-tried` has how each service did last, found by a hash of what it was asked with, so
the result of another key, model or address does not count. Beside it is the model and voice the service took in the place of the ones that are set.
A save with `"partial": true` changes only what is in it; an empty one clears. `routes`, `listen` and `speak` come together or not at all. An older page and another Echo send all there is without that word, and what they leave out is cleared. A new plain field of an AI,
of listening or of speaking is a name in `conf_fields` (`direct_conf.c`) and a row in its form on the page; `direct-page` finds it in the code and saves, reads back and clears it.
A setting that can be changed by voice, for good or until some time, has words in `settings.c` (`said`, beside the table): that one line gives it to the AIs (`change_setting`)
and its words to the page. Beside them is how it is usually: an AI is told with each question when it is not. Mark only what does no harm and what a voice can take back. So the microphones are not among them: `stop_listening` can only switch them off, with the same rows for its end. What is on until when is in `state/night`.
`state/direct-usage` has this month's questions and seconds of live talk for each AI, counts only, and begins anew with the next month. How well questions were answered is in it too,
in lines that begin with a word: how many were asked, got no answer and had to wait for the worker; how long the first word took after the user's last, in six classes; and what failed, by part and
kind; and where that wait usually goes (`took`): the pause until the request counts as over, the words, the AI's first sentence and the voice's first sound, which together are the whole of it, each with
the service that did it, then the upload of the recording by itself, which is inside the words' time, and how long the speaker took to take the first sound. A usual time moves by a quarter with each
question, and one that is far off counts for three times the usual, so a service that hung once is not a slow one. They stay over the month's turn. The upload is also a line in the log
(`the upload of 96 kB took 180 ms`, with Requests' detail on). An older version skips those lines. The last 32 waits are in memory. All of it is `month` in `GET /api/direct`, and a part of what the tool `speaker_state` tells an AI that is asked how the Echo is.

## Asking an AI

There is one file for each kind of interface, `ai_<way>.c` ([`ai.h`](../src/hassmic/ai.h)): Claude's Messages, OpenAI's
Responses, and Chat Completions for Gemini, your own server and everybody else. A way writes the request and reads the answer; the tools, the
memory and what is done after a refusal are the same for all. A way also reads its service's stream (`part()`): it puts the events together to the same answer that
would have come at once, so there is one place that decides what an answer means. [`ai_along.c`](../src/hassmic/ai_along.c) does the asking on a thread of its own, so reading goes on
while the voice speaks. A server that answers at once although a stream was asked for is read as always; one that refuses a stream is asked again without. Which service has which is said once, in [`ai.c`](../src/hassmic/ai.c).

**How the speaker is, with each question.** An AI believes its own older words more than its instructions: after somebody had turned the volume by hand, "set it to 30" was answered "it is already at 30". So the question that is asked now, and no later one,
has a second part after the user's words: "(The speaker as of now: volume 70 percent, nothing plays.)" (`tools_now()`, `direct_tools.c`). It asks each part that has a state for a few words, never a name from outside; a new one adds its own there. It is made once for a question and stays the
same through its tools' rounds. A service whose messages are one string (`words` in `ai.h` is not set) gets it on a new line. What a connected program had asked aloud and still waits for is told there, too (`now_asked()`, `direct_now.c`): by which program and of what kind, not what.
Only the Echo that the program is connected to knows of it, as only that one has its tools. A live conversation, whose questions are sound, is told all of it when it begins and whenever it changes ([Live conversations inside](live.md#how-the-speaker-is)).

**Another AI in its place** (`ask_any()`, `direct_ask.c`). An AI is a service like those that listen and speak, and "which one failed lately" is one table for all of them (`down`, `direct_health.c`): a failure is marked by `health_went()`, and what is
marked comes second. Speech has one backup; the AIs stand in for each other in the order of the settings (`ai_now()`, `ai_else()`), each at most once for a question, never from one at home to the cloud (`talk_may()`), and not when the AI was named. It goes on to the next only while the list
of what was done is empty and nothing was said. A failed one rests for a minute, or ten for credit and a key, and not at all where the trouble was about that one question (refused, no room, an odd answer). One in the cloud
has two seconds to take the connection while another one stands by; once it did, it has its full time for the first word, as nobody can tell a slow answer from none. A speech service is known in the table by its address and key, an AI by all that its request depends on: after a change of the settings
it is another one, and is asked at once. A computer at home is looked for while the user still speaks (`look_ahead()`). That the user was told is kept with the last result (`told`), in memory only: after a restart it is said once more.
Nobody is told behind an answer that ends in a question, as the Echo listens then: the next answer says it.

**Done, and said, in one request.** An AI that uses a tool is asked again with what came of it, and that second request was a good part of the wait. A tool that only does something (`says` in the list of
[`direct_tools.c`](../src/hassmic/direct_tools.c)) has one more argument for a question's AI, `answer`: what to say once it is done, empty where the AI cannot know it yet (it has to write one: an argument that may be left out was). The tool runs first. Where it did just what it was asked, and tells
nothing that whoever asked does not know, it says so beside its result (`as_asked`, [`direct_call.h`](../src/hassmic/direct_call.h)), and the words are said (`use_tools()`, `direct_ask.c`). With several tools at once that has to hold for
every one. In any other case (an error, a volume that was clipped, another timer that runs too, a station with another name, no words) the AI is asked again with the results, which then say that its
words were not said. The conversation keeps the tool, its result and what was heard, as for any answer. Not for a routine, a live conversation or another program. A new tool gets `says` only if its result can be known beforehand, and sets
`as_asked` only where it was. The words are an argument and not the text beside the tool's use, because services take that for remarks on the way ("Let me look"): it does not say whether it
holds before or after the tool worked, and [Gemini's documentation](https://ai.google.dev/gemini-api/docs/function-calling) advises against asking for text there.

**How a connected service wants its tools used** comes from the service, never from us (`read_says()`, `direct_mcp.c`). MCP has a field for it, `instructions`, in the answer to `initialize` or, since 2026-07-28, to
`server/discover`. A service without it may have it as a prompt, as Home Assistant does. Prompts are for a user to pick, so one counts only if it is the service's only one, takes no arguments, and speaks as the
`assistant`: what a prompt says as the `user` is a request that nobody made. It is read with the list of tools, in the background and three seconds at most. A failure there costs the tools nothing, and what was read before stays.
It goes into the instructions as one quoted string, and is the same from question to question until the service says something else. The time and the place come behind it (`told_now()`), since many services charge less for a beginning that they had just before. Over 4,000 bytes the middle goes, from the start of one line that is not indented to the
start of another: a long text is mostly a list, and Home Assistant's rules stand behind the list since 2026.8 and stood before it until then. A service knows nothing of the Echo's own tools (Home Assistant: "This device is not able to start timers"), so the
AI is told that its words are about its own.

**Names of tools change.** Home Assistant writes the integration before them since 2026.9 (`intent__HassTurnOff`). So a tool that was switched off is known by its name without that as well (`mcp_own_name()`), and which tools `play_music`
stands in for is told by the words in a name ("search media", "play media": `named_for()`, `direct_tools.c`), not by a list of names.

## Sound

How a text becomes sound is one file for each kind of interface, `speech_<way>.c`, behind three functions (`struct speech_way`,
[`speech.h`](../src/hassmic/speech.h)): get ready, say this, give up. Only the second must be there. There are four: `speech_http.c` for `/audio/speech`,
`speech_realtime.c` for OpenAI, which ends `/audio/speech` on January 6, 2027, `speech_gemini.c` and `speech_elevenlabs.c`. **How sound becomes words** is one function
(`speech_hear`) in the same files. Which service has which is one table in [`speech.c`](../src/hassmic/speech.c). Another is one file, one line
there and its entry in `catalog.json`: [Add a service](add-a-service.md).

**Its speed** is made on the Echo, in one place for every service: OpenAI's live voice takes a speed of its own up to 1.5, the others none or only a wish in words. `direct_stretch.c` lays
the sound down anew in pieces of 15 ms, each from where it goes on best (WSOLA), so whole periods of the voice are left out or come twice and the pitch stays. At 100 nothing is touched. Three places hand
their sound through it: an answer (`direct_reply.c`), an episode (`direct_player.c`) and a live conversation (`live.c`). What counts how far the user has heard, the words on a Show too, counts
the sound as it is played; an episode's place is counted before it, in the episode's own seconds. The echo canceller hears what the speaker plays, so it needs nothing.
It takes 24 KB, 25 to 35 ms of sound ahead, and by counting its steps (1.35 million a second, about 20 cycles each) 2 to 3 % of a core of 1 GHz. **To measure that on an Echo:**
`make DEVICE=<codename> STUBS=1 build/<codename>/speed`, `adb push` it to `/data/local/tmp`, run it there. With `speed 150 in.wav out.wav` it makes a file to listen to.

## Saying an answer

`struct telling` in [`direct_reply.c`](../src/hassmic/direct_reply.c). What a model thought is taken out where the answer is read
(`ai_chat.c`, for servers that leave it in the text), so nothing after that sees it. [`direct_spoken.c`](../src/hassmic/direct_spoken.c) turns the written text into spoken text just before the voice, for
every service alike, and cuts it into pieces that end with a sentence. How much a service says at once is its own limit, in the table of `speech.c`; one that takes less says so and gets less.
The next piece is asked for once the one before is there and at most 30 seconds are left to play, so those bridge the wait and little is paid for that nobody hears.
While the AI still writes, only whole sentences are said that nothing to come can change (`spoken_so_far()`). The first piece has 60 bytes at least, so that it bridges the wait for the
second. It has 200 while the AI may still use a tool: what it says before that ("Let me look") is a sentence or two and not the answer. A shorter answer need not wait for
its end either: once two seconds of it are whole sentences the voice is asked for them, and their sound is held until the AI has ended without a tool (`held()`), or is dropped
if it uses one. The voice needs about as long for its first sound as the AI for the rest of a short answer, so the two wait at the same time. The log says how much was
left ("the next piece of it comes with ... ms still to play"; 0 is a gap). How far the speaker came is known by the sound; within a piece the words are taken to be evenly spread.

**A wake word for nothing.** When the wake word cuts a reply, `tell_end()` hands the rest to `run_cut()` (`proto_direct.c`): the text from the start of the sentence that was cut
(`spoken_sentences()`), with what the voice had not been given yet. It is kept only if the next run starts at once and by the wake word, and it is said only if that run ends
with no talker or no words (`cut_goes()`), nothing rings, and at most 30 seconds have passed (`went_on()`, on the worker like a reminder). A "stop", the button, another question, a
conversation and a restart all drop it. The turn's answer then becomes what was heard of both parts (`talk_went_on()`).

## What the Echo says by itself

It is in one list, [`direct_own_words.h`](../src/hassmic/direct_own_words.h), and nowhere else. A sentence is whole, with places such as `{timer}` in it, because other
languages order their words otherwise. No translation is shipped: [`direct_own.c`](../src/hassmic/direct_own.c) hands the AI the list in parts, each with what is translated already, so that all
have the same tone. What comes back is not trusted: a sentence with a place lost or made up, a `%`, bytes that are no UTF-8 or far too many of them stays in English, alone. A translation is kept
with the English it was made from, so a changed sentence is translated anew. To add one, add a line to the list; a new kind of place is explained to the AI in `own_task()`.

**Without a voice.** With one key for everything, the service that speaks is the one that failed, and the sentence that says why cannot be spoken. So four sentences without a place in them
(`ALONE_*`) are said once by the household's voice while it works, and their sound is kept: [`direct_kept.c`](../src/hassmic/direct_kept.c), Opus in `state/direct-kept-<which>`, about 4 kB a second, 30 seconds
at most each. It is handed a voice as a function and sixteen bytes that tell that voice from another, and knows no service. Where no voice says any of a reply, `tell_end()` plays the one for the
voice's own trouble, the only one known for sure just then: not reached, no credit or a limit, the key refused, and one for all else. It goes through the same code as a voice's sound, so its speed, a cut and the Show's words
are those of any reply. Each file has what it was made by: another voice, service, language or wording makes it anew, in the background, once the Echo has rested for two minutes (`kept_thread`, `proto_direct.c`; a request ends it),
and the old one is said until then. A failure waits an hour, then twice as long each time. Nothing is said in the place of what nobody asked for (`unasked`): a reminder then rings, stays in
`state/direct-timers.json` as `unsaid`, and is tried again until a voice says it or twelve hours are over.

## Models and services

**No name of a model or a voice and no address of a service is in the code** (`make unit-catalog` looks). They are in
[`catalog.json`](../catalog.json), with all else there is to know of a service, and many services are nothing more than an entry there
([Add a service](add-a-service.md)). Any other model works by its name alone. To suggest a new model, change that file: Echos in direct mode
read it from the default branch within a day (a fork's Echos from the fork, as its updates). `HASSMIC_CATALOG` is another address for tests.
Only what this version has as well is taken from it: the same `version`, services and jobs, and names of plain characters. Addresses, links, notes and how a service is told names stay this version's. If anything of
that is missing or odd, all of it is left out, and the last good one stays (`state/catalog.json`, else the built-in one). So the worst a
wrong file can do is to suggest a name that a service does not have. Raise `version` only for a form that older Echos would misread; they
then keep the names they have.

Each service's own list (its form is in [`ai.c`](../src/hassmic/ai.c), or [`speech.c`](../src/hassmic/speech.c) for one that only hears and speaks, the reading in
[`direct_models.c`](../src/hassmic/direct_models.c)) is read in the background, never while somebody waits. A model past its last day, or
one the service refuses, gives way to the one on the list whose name is most like the suggested one. For thinking it has to be called
the same as the chosen one but for the version, else the suggested one is taken: another word in the name may stand for a dearer model.

## A program that connects itself

**Connect a coding agent…** makes a code that works once, within ten minutes. Any program can use the same door and become a
connection of the Echo. The Echo never goes to the program, so the program needs no open port and may sit behind a firewall
([`direct_held.c`](../src/hassmic/direct_held.c)).

Such a program does what the Echo's answers say. So nothing secret goes over the network, where whoever stands at the Echo's address
would get it: with every request both sides prove that they know a key, and the key itself is made of the code on both sides
([`direct_serve.c`](../src/hassmic/direct_serve.c)).

```python
import hashlib, json, secrets, urllib.request
ECHO, CODE = "http://192.168.1.50:28931/mcp", "echo_THE_CODE"

def proof(key, *parts): return hashlib.blake2b("\n".join(parts).encode(), key=key, digest_size=16).hexdigest()

code = hashlib.blake2b(CODE.encode(), digest_size=32).digest()
body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "connect", "params": {"title": "Workshop"}})
nonce = secrets.token_hex(16)
ask = urllib.request.Request(ECHO, body.encode(), {"Authorization": f"Echo - 0 {nonce} " + proof(code, "hassmic program ask 1", "-", "0", nonce, body)})
with urllib.request.urlopen(ask) as r:
    answer = r.read().decode()
    assert r.headers["Echo-Proof"] == proof(code, "hassmic program answer 1", nonce, str(r.status), answer)      # it is the Echo
key = hashlib.blake2b(("hassmic program key 1\n" + nonce).encode(), key=code, digest_size=32).digest()
print(json.loads(answer)["result"]["name"], key.hex())
```

The answer has the `name` by which the Echo is found in the network should its address change. From then on the program proves `key`
in place of the code, and sends `Echo <start> <count> <nonce> <proof>`: `start` and `count` begin as `-` and `0`, and `count` grows with
each request. An Echo that has other ones, as after its restart, answers `409` with `{"start", "count"}`, proven like every answer: take
them and ask again. An answer without the right `Echo-Proof` is not the Echo's, and nothing in it is to be used. The program:

- sends `wait`, again and again. The answer comes when the Echo asks something of it, as `{"requests": [...]}`, or empty after half a
  minute. The requests are MCP's own: `tools/list`, `tools/call`. One wait at a time: a newer one ends the one before.
- sends each answer as a POST of its own, the JSON-RPC response as it is, of at most 16 kB. It gets `202`.
- sends `notifications/tools/list_changed` when its tools are others, and `disconnect` to leave.
- may send `notifications/now` with `{"waits": ["shop"], "works": ["blog"]}`, the names of what waits for the user and what works, whenever
  that changes: an Echo with a screen shows it [on its clock](wiki/Coding-agents.md#on-the-clock-of-an-echo-show). With them, `"names": ["shop", "docs"]` is what somebody may
  call by name now, the most likely first: the service that hears the user is told, so that it hears them right (32 of a program at most, each 50 bytes and 5 words at most). The
  Echo forgets all of it when the program was away, so send it anew whenever `tools/list` is asked for. An older Echo ignores it.
  Beside them, `"asked": [{"kind": "permission", "ago": 3, "for": 87}]` is what it had the Echo ask aloud and still waits for: `permission`, `choice`, `answer` (in words) or `task` (whether one shall start),
  how many seconds ago, and for how many more. An AI is told of it with each question by voice, so that it knows what "don't let it" is about. Send all that waits, and send it anew once something was answered or withdrawn; after `for` it ends by itself.
  Send it only after `say` said yes: a program that had nothing said is not believed. What is left out of the note stays as it was.
- may use the Echo's own tools the same way, `tools/call` with `say` for one.

While it waits, the page shows it as there. A request that is not answered within some seconds is given up. At most four programs.

## Certificates

Which one counts is decided in one place for every connection, [`tls.c`](../src/hassmic/tls.c), before anything is sent. What somebody trusted is in `state/trusted-certs`
([`trust.c`](../src/hassmic/trust.c)): host, port and the SHA-256 of the whole certificate, not of its key. That is the fingerprint browsers and `openssl` show, so it can be
compared; the price is another click after a renewal, even with the same key. The page can trust only the certificate that was refused there last, by its fingerprint. A trusted one
takes the place of the usual check for that server, names and dates included. For all others the authorities on Mozilla's list count, which is
[built in](../DEVELOPMENT.md#root-certificates) and as new as the release. A public name that somebody makes lead to a device at home gets no offer, because the name has to be one of the home as well.
The usual updates and plugins come from GitHub, a public service, so nothing here applies to them. An update or plugin server of your own at home can be trusted like any other; the signature is checked all the same.
With **Check HTTPS certificates** off, media and Music Assistant take any certificate, also in place of a trusted one.

## Tests

| | On a PC, against stand-ins of the services |
|---|---|
| `tests/fake_direct.py` | runs it on a PC against stand-ins of the services, the settings page included |
| `tests/fake_direct_ai.py` | the ways to ask an AI |
| `tests/fake_direct_call.py` | "call Mum": which numbers the connected phone is told to dial, and when none |
| `tests/fake_direct_own.py` | what the Echo says by itself in another language: its translation, a bad one, and none |
| `tests/fake_direct_alarm.py` | alarms and timers, and what says its name before it rings |
| `tests/fake_direct_faults.py` | what happens when something goes wrong in the middle of a question, servers with a certificate of their own, and what is said when no service answers (`mute`) |
| `tests/unit/direct_kept_test.c` | the sentences that are kept as sound: made once for a voice, and a file that is cut or garbled |
| `tests/fake_direct_lossy.py` | a network that loses what is sent |
| `tests/fake_direct_models.py` | the services' lists and the suggested names |
| `tests/fake_direct_speak.py` | speaking and listening at OpenAI and Gemini, retired models and voices |
| `tests/fake_direct_along.py` | answers that are said while they are written, and how soon the Echo begins (`pace`) |
| `tests/fake_direct_long.py` | long answers, the silence between their pieces, and what counts as said |
| `tests/fake_direct_parts.py` | where the seconds of a wait go, and an answer that the wake word cut for nothing |
| `tests/fake_direct_radio.py` | the radio, podcasts, sleep sounds and the sleep timer |
| `tests/unit/direct_stretch_test.c` | speech at another speed: its length, its pitch, no clicks |
| `tests/unit/direct_noise_test.c` | ten minutes of each sleep sound: their level and spectrum |
| `tests/fake_direct_music.py` | music by name, against a stand-in of Music Assistant |
| `tests/fake_direct_senses.py` | the senses, the alarms and what they tell |
| `tests/fake_direct_phone.py` | texts to the phone |
| `tests/fake_direct_connect.py` | the connections |
| `tests/fake_direct_serve.py` | other programs |
| `tests/fake_direct_hostile.py` | somebody in the home network who means harm: every path without a login, broken requests, slow connections |
| `tests/fake_direct_desk.py` | coding agents: the desk, set up by the page's line, between a stand-in agent and the Echo (`tests/desk_real_claude.py` is the same with the real Claude Code, and costs a few cents; `tests/desk_real_opencode.py` with the real OpenCode and a stand-in for its AI, for nothing; `tests/desk_real_setup.py` pastes the line on this computer for real, and has the real Claude Code ask in its question window, with a stand-in for its AI, at no cost) |
| `tests/unit/desk_test.py` | the desk's rules without an Echo, in some seconds: what the agents tell goes in, what the room hears comes out. A new rule is tested here |
| `tests/fake_direct_page.py` | what the Overview shows and does |
| `tests/fake_direct_update.py` | a new version from the settings page |
| `tests/fake_direct_memory.py` | what it remembers, and the lists |
| `tests/fake_direct_home.py` | that an AI in the cloud gets nothing of what was said to one at home |
| `tests/everyday.py` | the everyday requests with a real AI, counted by what happened ([DEVELOPMENT.md](../DEVELOPMENT.md)) |
| `tests/unit/direct_shared_test.c` | how paired Echos come to have the same |
| `tests/fake_direct_live.py` | live conversations, against a stand-in of each provider |
