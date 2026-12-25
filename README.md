# Echo Direct

**Turn an old Amazon Echo into a voice assistant that talks straight to the AI you choose: Claude, Gemini, OpenAI or
your own server. No Alexa, no hub and no PC needed.**

- **A name picks the AI.** "Alexa, ..." asks your usual one, "Alexa, smart ..." a stronger one, "Alexa, local ..." the
  one on your own computer. You choose the names and the models.
- **Set up in the browser.** The Echo serves its own settings page: add an AI, paste its key, press Test.
- **Keeps the good hardware.** Amazon's microphone processing and wake word engine stay, so it still hears you across
  the room and over its own music.
- **Your voice can stay at home.** An old PC can turn speech into words, so no recording leaves the house.
- **Timers, reminders, the weather, the volume, the time**: the AI does them on the Echo itself.
- **Hands for the house.** Connect Home Assistant, or any MCP server, and the AI can switch lights, the TV or a PC.
- **Internet radio** without an account: "play some jazz radio".
- **Senses.** Ask whether it is dark or something moves. It can tell you, and your phone, that it may have heard a smoke
  alarm or breaking glass; it does not replace a real one.
- **A real conversation.** It remembers the last few questions, and you can interrupt it.
- **Says what is wrong**, aloud: no credit left, a key that is not accepted, a service that is down.
- **Or all Home Assistant.** One button makes it a Home Assistant voice satellite instead.

![The AI page: who answers to which name, the services that listen and speak, your place, and the folded parts below](docs/img/ai-page.png)

> [!IMPORTANT]
> **Echo Direct is built on [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist) by
> [Julian Imhof](https://github.com/Gamer92000) and its contributors.** The software that runs on the Echo, `hassmic`,
> is their work: the microphones, wake word, light ring, music, Bluetooth, settings page and installer. Echo Direct adds
> direct mode and its AI page. Getting into the Echo at all is [R0rt1z2](https://github.com/R0rt1z2)'s work
> ([amonet](https://github.com/R0rt1z2/amonet), [kamakiri](https://github.com/R0rt1z2/kamakiri),
> [kaeru](https://github.com/R0rt1z2/kaeru) and the XDA threads). Without them none of this would run.

> [!WARNING]
> **Early.** Direct mode runs on one Echo 2 so far, besides its tests on a PC. It gives up some of what the original
> does with Home Assistant: [the list](docs/direct.md#what-direct-mode-does-not-do). Installing means unlocking the Echo, which can break it: read the original project's
> [warnings](docs/echo-dot-assist.md) first. No warranty.

## How it works

```
"Alexa, smart, why is the sky blue?"
   on the Echo    wake word, microphones, the end of the request
   speech to text                         OpenAI, or a server of yours
   the AI that "smart" names              Claude, Gemini, OpenAI, Ollama, LM Studio, vLLM, ...
   text to speech                         OpenAI, or a server of yours
   on the Echo    speaker
```

Nothing is uploaded until the wake word or the button, and only when somebody spoke. Each key goes to its own service
only. [Direct mode in detail](docs/direct.md).

## Supported Echos

Echo Dot 2 and 3, Echo 2, Echo Input and four Echo Shows with the guided setup; Echo Dot 4 and 5 and Echo 4 by hand:
[the list](docs/echo-dot-assist.md#supported-echos), with what each needs. Direct mode is being built on an Echo 2.

## Requirements

A supported Echo that you unlock yourself, and a Linux PC for the installation only:
[the details](docs/echo-dot-assist.md#requirements).

## Install

1. **Install** `hassmic` on the Echo as the [original guide](docs/echo-dot-assist.md#install) says, but from this
   repository. There are no ready-made downloads yet: it is [built on your PC](DEVELOPMENT.md).
2. Open `http://<the Echo's address>:28931/` and let your browser in with the Echo's action button.
3. On the **AI** page add an AI, set up listening and speaking, press **Test** on each, then **Answer directly**.

The AI services bill you for what you use. Set a spending limit with each.

## Updating

[From your PC over Wi-Fi](docs/echo-dot-assist.md#updating). Leave **Online updates** off: with Home Assistant they
bring the original project's builds, which have no direct mode.

## When something is wrong

The Echo says why it cannot answer, and the AI page has [the details](docs/direct.md#when-something-fails). For the
rest: [the original's help](docs/echo-dot-assist.md#when-something-is-wrong).

## Plans

- [x] Several AIs by name, conversation memory, interrupting
- [x] The AI settings page, a test for each service, spoken error messages
- [x] Tried on an Echo 2 (`radar`)
- [x] Timers, reminders, the time, the weather, music controls
- [x] A second speech service that stands in when the first is down
- [ ] Home Assistant and direct mode at the same time: lights, TV, music, sensors
- [ ] MCP servers
- [x] An optional helper on a PC: [speech at home](docs/helper.md)

## Documentation

- [Direct mode](docs/direct.md)
- [Speech at home](docs/helper.md): your voice stays in your own network
- [Everything the original does](docs/echo-dot-assist.md), and the original [wiki](docs/wiki/Home.md)
- [Development](DEVELOPMENT.md)

## License

[MIT](LICENSE), as the original. Third-party code keeps its own licence: [NOTICE](NOTICE).
