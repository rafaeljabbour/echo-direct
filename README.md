# Echo Direct: Claude, Gemini or ChatGPT on an Amazon Echo

[![Build](https://github.com/rafaeljabbour/echo-direct/actions/workflows/build.yml/badge.svg)](https://github.com/rafaeljabbour/echo-direct/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/rafaeljabbour/echo-direct)](https://github.com/rafaeljabbour/echo-direct/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

**Turn an old Amazon Echo into a voice assistant that talks straight to the AI you choose: Claude, Gemini, OpenAI or
your own server (Ollama, LM Studio). No Alexa, no hub, and no PC once it is installed.**

[Install](#install) · [What it can do](#what-you-can-say) · [Supported Echos](#supported-echos) · [Questions](https://github.com/rafaeljabbour/echo-direct/discussions)

- **A name picks the AI.** "Alexa, ..." asks your usual one, "Alexa, smart ..." a stronger one, "Alexa, local ..." the
  one on your own computer. You choose the names and the models.
- **Set up in the browser.** The Echo serves its own settings page: paste one key, and it says whether it works.
- **Keeps the good hardware.** Amazon's microphone processing and wake word engine stay, so it still hears you across
  the room and over its own music.
- **Your voice can stay at home.** An old PC can turn speech into words, so no recording leaves the house.
- **Timers, reminders, routines, the weather, the volume, the time**: the AI does them on the Echo itself.
- **Hands for the house.** Connect Home Assistant, or any MCP server, and the AI can switch lights, the TV or a PC.
- **A voice for your programs.** Claude Code and others can use the Echo: "tell me when the build is done".
- **Internet radio** without an account: "play some jazz radio".
- **Senses.** Ask whether it is dark or something moves. It can tell you, and your phone, that it may have heard a smoke
  alarm or breaking glass; it does not replace a real one.
- **A real conversation.** It remembers the last few questions, and you can interrupt it.
- **Shopping and other lists.** "Put milk on the shopping list", then open the Echo's page on your phone in the shop.
- **It knows your calendar.** "When is my dentist appointment?" Google, Outlook or iCloud, without a sign-in.
- **It remembers for good** what you ask it to, and learns names and tastes from what you say. "What was that restaurant you told me about
  yesterday?" works too. It is kept on the Echo, and you can [switch it off](docs/direct.md#what-it-can-do).
- **Or a live one**, with Gemini or ChatGPT: "Alexa, talk to Gemini", then speak back and forth
  [without the wake word](docs/direct.md#live-conversations).
- **Several Echos work together.** Only the one that heard you best answers, and you can
  [talk from one to another](docs/direct.md#several-echos). Set up one and copy its AIs to the rest.
- **Says what is wrong**, aloud: no credit left, a key that is not accepted, a service that is down.
- **Or all Home Assistant.** One button makes it a Home Assistant voice satellite instead.

![The AI page: who answers to which name, the services that listen and speak, your place, and the folded parts below](docs/img/ai-page.png)

## What you can say

| Say "Alexa, ..." | What happens |
|---|---|
| "why is the sky blue?" | your usual AI answers. Ask again within five minutes ("Alexa, and at sunset?"), and it knows what you mean. When it asks you something, just answer: no wake word |
| "smart, plan my weekend" | the AI you named "smart" answers |
| "talk to Gemini" | a live conversation, until you say "stop" |
| "set a timer for ten minutes", "remind me every weekday at eight to take out the bins" | on the Echo itself |
| "play some jazz radio" | internet radio, no account |
| "turn off the kitchen lights", "open Netflix on the TV" | through Home Assistant or another MCP server, if you connect one |
| "drop in on the kitchen" | you talk to whoever is there |
| "tell everyone that dinner is ready" | your other Echos say it aloud |
| "is it dark in here?", "tell me if something moves" | the Echo's own sensors |

> [!IMPORTANT]
> **Echo Direct is built on [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist) by
> [Julian Imhof](https://github.com/Gamer92000) and its contributors.** The software that runs on the Echo, `hassmic`,
> is their work: the microphones, wake word, light ring, music, Bluetooth, settings page and installer. Echo Direct adds
> direct mode and its AI page. Getting into the Echo at all is [R0rt1z2](https://github.com/R0rt1z2)'s work
> ([amonet](https://github.com/R0rt1z2/amonet), [kamakiri](https://github.com/R0rt1z2/kamakiri),
> [kaeru](https://github.com/R0rt1z2/kaeru) and the XDA threads). Without them none of this would run. Live conversations
> with Gemini build on [saferayar](https://github.com/saferayar)'s
> [work for echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist/pull/439).

> [!WARNING]
> **Early.** Direct mode runs on two Echos so far, an Echo 2 and an Echo Show 8 (1st gen). The other models build and
> pass the tests on a PC, but nobody has reported on them yet. It gives up some of what the original does with Home
> Assistant: [the list](docs/direct.md#what-direct-mode-does-not-do). Installing means unlocking the Echo, which can break
> it: read the original project's [warnings](docs/echo-dot-assist.md) first. No warranty.

## How it works

```
"Alexa, smart, why is the sky blue?"
   on the Echo    wake word, microphones, the end of the request
   speech to text                         OpenAI, Gemini, or a server of yours
   the AI that "smart" names              Claude, Gemini, OpenAI, Ollama, LM Studio, vLLM, ...
   text to speech                         OpenAI, Gemini, or a server of yours
   on the Echo    speaker
```

Nothing is uploaded until the wake word or the button, and only when somebody spoke. Each key goes to its own service
only. [Direct mode in detail](docs/direct.md).

The code has two halves. **The body** hears, speaks and shows: that is echo-dot-assist, and its updates are merged here.
**The brain** decides what to say and do: the AIs, the memory, the tools and the connections. That half is ours.
[Where the line runs, and where it is going](docs/architecture.md).

## Supported Echos

Echo Dot 2 and 3, Echo 2, Echo Input and four Echo Shows with the guided setup; Echo Dot 4 and 5 and Echo 4 by hand:
[the list](docs/echo-dot-assist.md#supported-echos), with what each needs. Direct mode has run on the Echo 2 and the Echo
Show 8 (1st gen).

## Install

**You need** a [supported Echo](#supported-echos), a PC running Linux (a live USB stick is enough; not a virtual machine) and
an API key for one AI. Plan about an hour. Unlocking is the hard part: some models take only a cable, others have to be opened
and soldered, as [the list](docs/echo-dot-assist.md#supported-echos) says.

1. On the Linux PC, run:

   ```sh
   curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | bash
   ```

   It downloads the newest release into `~/echo-direct` and guides you step by step: which Echo, the unlock, your Wi-Fi. Nothing
   touches the Echo until you type `yes`. Stop whenever you like and run it again to go on. To read it first:
   [install.sh](install.sh).
2. When it is done, open the address it shows, `http://<the Echo's address>:28931/`, and press the Echo's action button to log in.
3. Press **Set up…** and paste a key. One from OpenAI or Gemini is all it takes (Google has a free tier); with Claude add a speech service. At "Ready", say "Alexa".

The AI services bill you for what you use. Set a spending limit with each.

**Already running the original `hassmic`?** No unlock and no cable: on the PC you set it up from, run the [update command](#updating)
below. It finds the key in `~/echo-dot-assist` (elsewhere: put `ECHO_DOT_ASSIST_DIR=/your/folder` before `bash`). Your settings
stay, and the Echo keeps answering through Home Assistant until you add an AI on the **AI** page and choose **Answer directly**.
To go back, run `DEVICE=<model> scripts/ota-push.sh <the Echo's address>` in your old folder (the model's short name: `radar`, `donut`).

## Updating

On the settings page, set **System** > **Online updates** to **Release**. From then on the Echo looks for new versions itself, and the
Overview shows **Install…** when there is one. Nothing is installed until you press it.

Or on the PC you installed from:

```sh
curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | bash -s -- update <the Echo's address>
```

Either way it goes over Wi-Fi, your settings stay, and an update that does not start is undone by itself. [More](docs/echo-dot-assist.md#updating).

## When something is wrong

The Echo says why it cannot answer, and the AI page has [the details](docs/direct.md#when-something-fails). For the
rest: [the original's help](docs/echo-dot-assist.md#when-something-is-wrong).

## Plans

- [x] Several AIs by name, conversation memory, interrupting
- [x] Timers, reminders, the time, the weather, internet radio
- [x] Routines at a time: "every weekday at seven, tell me the weather and play the news"
- [x] Home Assistant and other MCP servers as tools: lights, TV, plugs
- [x] A second speech service that stands in when the first is down, and [speech at home](docs/helper.md)
- [x] Live conversations with Gemini and ChatGPT
- [x] Several Echos: the closest one answers, Drop In by room, announcements, and timers, volume and radio in another room
- [x] Looking things up on the web, through a search service you add with one press
- [ ] The brain behind clear contracts, so that a new AI or tool is one file ([the design](docs/architecture.md#the-design))
- [ ] Touch buttons on the Show's screen
- [x] A voice for each AI
- [x] Routines started by a phrase ("good morning")
- [x] Your calendars, to read
- [ ] Sign-in for services such as Gmail

## Help out

**Have an Echo other than the two above?** [Tell us how it went](https://github.com/rafaeljabbour/echo-direct/discussions): that helps
most. Then [reports of what went wrong](https://github.com/rafaeljabbour/echo-direct/issues/new/choose), and code:
[CONTRIBUTING.md](CONTRIBUTING.md) says where to start. A star helps others find the project.

## Documentation

- [Direct mode](docs/direct.md)
- [Speech at home](docs/helper.md): your voice stays in your own network
- [Everything the original does](docs/echo-dot-assist.md), and the original [wiki](docs/wiki/Home.md)
- [Architecture](docs/architecture.md): what is ours, what is the original's, and why
- [Security](docs/SECURITY.md), [what leaves the Echo](docs/direct.md#what-leaves-the-echo)
- [Contributing](CONTRIBUTING.md) and [development](DEVELOPMENT.md)

## License

[MIT](LICENSE), as the original. Third-party code keeps its own licence: [NOTICE](NOTICE).
