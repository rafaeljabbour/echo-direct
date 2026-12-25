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

## Setting it up

Everything is on the **AI** page of the Echo's settings page, `http://<the Echo's address>:28931/#/ai`.

- **AIs**: the one marked Default answers when no name is said. The others answer to their **names**, said at the start
  of a request ("Alexa, smart ...", "Alexa, ask smart ..."). A name may be several words, and an AI may have several.
- **Service**: Claude, OpenAI, Gemini, or any server with an OpenAI-style API (Ollama, LM Studio, vLLM and others).
- **Listening** and **Speaking**: OpenAI, or a server with the same audio API.
- **A second service** for listening or speaking stands in by itself when the first one fails, for example OpenAI for
  when [your own computer](helper.md) is off. Without one, nothing goes anywhere else. "Alexa, use home speech" and
  "Alexa, use cloud speech" change which comes first, and **Ring colours** show which one is used.
- **Place and time**: the town, for the weather, and the time zone of the browser that saved last.
- **Instructions**: what every AI is told before your question.
- **Test** asks that one service and says what is wrong with it.
- **Answer directly** and **Use Home Assistant** switch between the two. The Echo's software starts again for it.

## What it can do

The AI chooses these by itself; just ask. They run on the Echo ([`direct_tools.c`](../src/hassmic/direct_tools.c)).

| | For example |
|---|---|
| Timers | "Set a pasta timer for nine minutes", "How long is left?" |
| Reminders, once, daily, on weekdays or weekly | "Remind me at eight tomorrow to take the bins out" |
| Time and date | "What day is it?" |
| Weather, from [Open-Meteo](https://open-meteo.com) | "Do I need an umbrella tonight?" |
| Volume | "A bit louder" |
| Music that already plays, from a phone or Music Assistant | "Skip this one" |
| Bluetooth pairing | "Let my phone connect" |
| The light sensor | "Is it dark in here?" |
| Where speech goes | "Use home speech" |

Timers and reminders survive a restart. One that came due while the Echo was off is said late, up to twelve hours.

## What direct mode does not do

These need Home Assistant for now: controlling other devices, announcements, playing from an address, sound detection,
Wi-Fi motion, the Bluetooth proxy, and Drop In. Several Echos in earshot of each other all answer. The AIs cannot look
things up online.

## When something fails

The Echo says why, and the AI page keeps the last reason with the service's own words.

| The Echo says | Usually |
|---|---|
| "can't reach ..." | the server is off, or the Echo is offline |
| "... doesn't accept its key" | the key is wrong or was deleted |
| "... has no credit left, or has reached its spending limit" | top up, or raise the limit, at the service |
| "... is getting too many requests" | wait a minute |
| "... doesn't know the model" | the model's name is misspelled or retired |
| "... is having trouble right now" | the service itself is down |

If the speaking service fails there is no voice to say it: the ring shows an error, and the page has the reason.

## What leaves the Echo

- Audio goes to the `listen` service, only after the wake word or the button, and only when a voice was heard (a TV's
  counts). If that service fails it goes to the second one, where you set one up.
- The words go to the AI that was named, with the time and your town. A question about the weather sends the town asked
  for to Open-Meteo. The last six questions and answers of five minutes go along, whichever AI
  answered them. They are kept in memory only.
- Each key goes only to its own service, and is never logged. The settings page seals it on the way to the Echo and
  never shows it again; a new address takes its key again. On the Echo the keys are in a file that root and `hassmic`
  can read: whoever gets a root shell there has them.
- A server with an `http://` address gets its key and your audio unencrypted: only for your own network.
- The time comes from an NTP server (pool.ntp.org), which is not authenticated.

## Under the hood

The page writes `/data/local/hassmic/state/direct.json`, read again for every request, and `state/connect` for the mode,
which goes over `PROTO` in [`hassmic.conf`](wiki/Advanced.md#hassmicconf).

Keep **Online updates** off: with Home Assistant they install the original project's builds, which have no direct mode.

## Tests

`tests/fake_direct.py` runs it on a PC against stand-ins of the services, the settings page included.
