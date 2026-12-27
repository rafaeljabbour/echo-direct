# Echo Direct: Claude, Gemini or ChatGPT on an Amazon Echo

[![Build](https://github.com/rafaeljabbour/echo-direct/actions/workflows/build.yml/badge.svg)](https://github.com/rafaeljabbour/echo-direct/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/rafaeljabbour/echo-direct)](https://github.com/rafaeljabbour/echo-direct/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

**Turn an old Amazon Echo into a voice assistant that talks straight to the AI you choose: Claude, Gemini, OpenAI or
your own server. No Alexa, no hub, and no PC once it is installed.**

[Supported Echos](#supported-echos) · [Install](#install) · [What you can say](#what-you-can-say) · [Documentation](#documentation) · [Questions](https://github.com/rafaeljabbour/echo-direct/discussions)

<img src="docs/img/show-weather.png" width="560" alt="An Echo Show's screen: the question 'What's the weather like?' with the answer below it, and a card beside it with the weather in Oslo for seven days">

<sub>An answer on an Echo Show, drawn on the PC by the Echo's own code. Echos without a screen just say it.</sub>

- **A name picks the AI.** "Alexa, ..." asks your usual one, "Alexa, smart ..." a stronger one.
- **One key is enough.** Paste it on the page that the Echo serves itself.
- **It answers in the language you ask in.** Its own sentences, such as "your timer is done", are in your household's language.
- **It hears you across the room**, over its own music, and you can interrupt it. Amazon's microphone processing and wake word engine stay.
- **It does the everyday things too**: alarms, timers, reminders, lists, the weather, radio, podcasts.
- **It answers and is quiet.** No ads, no "by the way", and with several Echos only the nearest one answers.
- **It works with your home**, through Home Assistant or any MCP server.
- **It no longer talks to Amazon.** Your voice goes out only when you say the wake word or press the button. [What leaves the Echo](docs/direct.md#what-leaves-the-echo).

## Supported Echos

**Turn your Echo over: the model number is on the bottom.**

| Model number | Echo | Way in | Has run Echo Direct |
|---|---|---|---|
| C7H6N3 | [Echo Show 8](devices/crown/README.md) (1st gen, 2019) | a cable | **yes** |
| RS03QR | [Echo Dot 2](devices/biscuit/README.md) (2016) | a cable | not reported yet |
| H23K37 | [Echo Show 5](devices/checkers/README.md) (1st gen, 2019) | a cable | not reported yet |
| C76N8S | [Echo Show 5](devices/cronos/README.md) (2nd gen, 2021) | a cable | not reported yet |
| A8H3N2 | [Echo Show 8](devices/athena/README.md) (2nd gen, 2021) | a cable | not reported yet |
| C1125P | [Echo Input](devices/cupcake/README.md) (2018), which needs a speaker | a cable | not reported yet |
| XC56PY | [Echo 2](devices/radar/README.md) (2017) | open it and solder | **yes** |
| D9N29T | [Echo Dot 3](devices/donut/README.md) (2018) | open it, wires on test pads | not reported yet |
| B7W64E | [Echo Dot 4](devices/brownie/README.md) (2020) | open it and solder, no guided setup | not reported yet |
| L4S3RE | [Echo 4](devices/laser/README.md) (2020) | open it and solder, no guided setup | not reported yet |
| C2N6L4 | [Echo Dot 5](devices/cannoli/README.md) (2022) | open it and solder, no guided setup | not reported yet |

**Not on the list? Then it does not work today**, look-alikes such as the Echo Dot 3 with C78MP8 or with a clock (36EBT3) included: [every other Echo](devices/MODELS.md).

## Before you start

> [!WARNING]
> - **Keep the Echo off Wi-Fi and out of the Alexa app from now on.** An update from Amazon can close the way in.
> - **A used Echo was most likely updated until the day it was unplugged.** Look in its forum thread (each model's page links it) whether yours still opens, before you buy a cable or an Echo.
> - **It can break the Echo for good.** Use one you can do without. No warranty.
> - **You unlock it by hand**, as a forum thread says, on a PC running Linux. If you have never used a command line, have
>   somebody with you who has. Our estimate: an evening with a cable, a weekend with soldering.

## Install

**You need** a PC running Linux and a key for one AI. A live USB stick will do, with [a second drive](docs/start.md#from-a-live-usb-stick); a virtual machine will not. Gemini has a free tier;
the others bill you for what you use ([about half a cent a question](docs/direct.md#what-a-question-costs)), so set a spending limit there. [Some subscriptions include it](docs/direct.md#what-a-question-costs).

1. On the PC, run:

   ```sh
   curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | bash
   ```

   It guides you, and nothing touches the Echo until you type `yes`. Stop whenever you like: run it again to go on. Only looking? Put `-s -- --dry-run` after `bash`.
2. Open the address it shows, `http://<the Echo's address>:28931/`, and press the Echo's action button to log in (on an Echo Show both
   volume keys together, briefly).
3. Press **Set up…** and paste a key. At "Ready", say "Alexa, why is the sky blue?"

**Next: [the first day](docs/start.md).** Is your Echo unlocked already? You can also set it up [from Windows](docs/WINDOWS.md). Does it run echo-dot-assist? Then it needs [no cable](docs/start.md#from-echo-dot-assist).

## What you can say

| Say "Alexa, ..." | What happens |
|---|---|
| "why is the sky blue?", then "Alexa, and at sunset?" | your usual AI answers, and knows what you mean |
| "smart, plan my weekend" | the AI you named "smart" answers |
| "talk to Gemini" | a live conversation, until you say "stop" |
| "wake me at seven", "set a timer for ten minutes" | they ring without the internet too |
| "put milk on the shopping list" | "send me the shopping list" puts it on your phone |
| "play some jazz radio", "play the latest Daily" | radio and podcasts, no account |
| "turn off the kitchen lights" | through Home Assistant, if you connect it |
| "drop in on the kitchen" | you talk to whoever is there |

[Everything it can do](docs/direct.md#what-it-can-do). Not "Alexa"? There are [other wake words](docs/wiki/Wake-words.md).

## Updating

The Echo looks for a new version once a day, and the Overview shows **Install…**. Nothing is installed until you press it. Or, on the PC you installed from:

```sh
curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | bash -s -- update <the Echo's address>
```

Your settings stay, and an update that does not start is undone by itself. An Echo set up before 2026-12-26 needs the command once.

## Going back to Amazon's software

On the PC you installed from, with the USB cable in: `scripts/install-system.sh --uninstall`. [What differs between models](docs/start.md#going-back). Once Amazon has updated the Echo,
you may not be able to install Echo Direct again.

## When something is wrong

The Echo says aloud why it cannot answer: [what to do](docs/direct.md#when-something-fails). For the rest: [the original's
help](docs/echo-dot-assist.md#when-something-is-wrong), or [ask](https://github.com/rafaeljabbour/echo-direct/discussions).

## Documentation

- [The first day](docs/start.md): from the drawer to the first answer, a second Echo, a new router
- [Direct mode](docs/direct.md): everything it can do, and how to set it up
- [Speech at home](docs/helper.md): your voice stays in your own network
- [Coding agents](docs/wiki/Coding-agents.md): Claude Code or Codex asks in the room, and takes a task by voice
- [The original's features](docs/echo-dot-assist.md) and [wiki](docs/wiki/Home.md): buttons, ring, sounds, Bluetooth
- [Security](docs/SECURITY.md), and [found a hole?](SECURITY.md)
- For developers: [architecture](docs/architecture.md), [development](DEVELOPMENT.md)

## Help out

**It is early: only two models have run it.** [Tell us how yours went](https://github.com/rafaeljabbour/echo-direct/issues/new?template=it-works.yml): that helps
most. Then [what went wrong](https://github.com/rafaeljabbour/echo-direct/issues/new/choose), and [code](CONTRIBUTING.md). A star helps others find the project.

## Thanks

**Echo Direct is built on [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist) by
[Julian Imhof](https://github.com/Gamer92000) and its contributors.** What runs on the Echo, `hassmic`, is their work: microphones, wake word, light ring, music, Bluetooth, settings page and
installer. Echo Direct adds direct mode and its AI page. Getting into the Echo at all is [R0rt1z2](https://github.com/R0rt1z2)'s work
([amonet](https://github.com/R0rt1z2/amonet), [kamakiri](https://github.com/R0rt1z2/kamakiri),
[kaeru](https://github.com/R0rt1z2/kaeru) and the XDA threads). Live conversations with Gemini build on [saferayar](https://github.com/saferayar)'s
[work for echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist/pull/439).

## License

[MIT](LICENSE), as the original. Third-party code keeps its own licence: [NOTICE](NOTICE).
