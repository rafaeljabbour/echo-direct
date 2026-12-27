# The first day

From an Echo in a drawer to one that answers, without Home Assistant. Each part links to where there is more.

[Install](#install) · [Give it an AI](#give-it-an-ai) · [Say something](#say-something) · [Make it yours](#make-it-yours) · [A second Echo](#a-second-echo) ·
[Updates](#updates) · [New router, new password](#new-router-new-password) · [Going back](#going-back)

## Install

1. **Check the model number** on the bottom of the Echo against [the list](../README.md#supported-echos), and read
   [Before you start](../README.md#before-you-start). Do not plug it in to see whether it works: on Wi-Fi it may update itself.
2. **Open its page** from that list, for what you need: a cable that carries data, or a soldering iron.
3. **Run the command** under [Install](../README.md#install) on the Linux PC. It asks which Echo it is, sends you to the forum thread for the
   unlock, waits, and does the rest.
4. **Keep the folder** `~/echo-direct`, or at least `secrets/update.key` in it: without that key the PC cannot update the Echo.

### From a live USB stick

The session's own folders are in the PC's memory, so a restart deletes them, the update key too. Plug in a second drive, format it as Ext4
(in Ubuntu: the program **Disks**; it erases the drive), and put its place into the command:

```sh
curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | ECHO_DIRECT_DIR=/media/<the drive>/echo-direct bash
```

An Echo Show takes about 7 GB there, the others under 1 GB.

### From echo-dot-assist

An Echo that runs the original `hassmic` needs no unlock and no cable. On the PC you set it up from, run the
[update command](../README.md#updating). It finds the key in `~/echo-dot-assist` (elsewhere: put `ECHO_DOT_ASSIST_DIR=/your/folder` before `bash`).
Your settings stay, and Home Assistant goes on answering until you add an AI on the **AI** page and press **Answer directly…**.

To go back to the original, run `DEVICE=<model> scripts/ota-push.sh <the Echo's address>` in your old folder (the model's short name:
`radar`, `donut`).

## Give it an AI

1. Open `http://<the Echo's address>:28931/`, the address the setup showed, on a phone or PC in the same network.
2. To log in, press the Echo's action button, the one with the dot. An Echo Show has none: press both volume keys together, briefly.
3. Press **Set up…**, choose a service, make a key there and paste it.

| Service | What it costs | Also needs |
|---|---|---|
| Gemini | [a free tier](https://ai.google.dev/gemini-api/docs/pricing) with a daily limit; Google may use what you say there to improve its products | nothing |
| OpenAI | by use, [apart from a ChatGPT subscription](https://help.openai.com/en/articles/9039756): set up billing there first | nothing |
| Claude | by use, [apart from a Claude subscription](https://support.claude.com/en/articles/9876003) | a speech service: OpenAI, Gemini or [your own computer](helper.md) |
| Your own server | nothing | the same |

Google's terms are for users of [18 or older](https://ai.google.dev/gemini-api/terms), and not for an app that children are likely to use. [The other services](direct.md#setting-it-up).

Where you pay, a question costs [about half a cent](direct.md#what-a-question-costs). Set a spending limit at the service. [More](direct.md#setting-it-up).

## Say something

At **Ready**, the Overview asks once whether the AIs may search the web, and [says who sees the search words](direct.md#connections). Yes or No, both are fine:
you can change it later.

Say "Alexa, why is the sky blue?". Then "Alexa, set a timer for ten minutes". The Overview has more under **Try saying**,
and [here](direct.md#what-it-can-do) is all of it.

It does not answer? The Overview says what is wrong, and [this table](direct.md#when-something-fails) what to do.

## Make it yours

On the **AI** page:

- **Your place**: your town, for the weather.
- **Who answers**: add a second AI with a name, such as "smart", and say "Alexa, smart, ...".
- **Connections**: [Home Assistant, web search or a calendar](direct.md#connections).

Children or guests in the house? Holding the action button for 10 seconds erases everything. **Voice** > **Action button** switches that off.

Press **Add a note** under the Echo's name and write its room, "Kitchen". Your other Echos call it that.

## A second Echo

1. On the same PC: `scripts/setup.sh --restart` in the folder `~/echo-direct`.
2. Pair the two on the **Echos** page: hold both volume buttons for 2 seconds on one, then on the other
   ([more](direct.md#several-echos)).
3. On the first one: **AI** > **Your other Echos** > **Copy…**. The second has the same AIs and keys then; there is nothing to type again.

## Updates

The Echo looks for a new version once a day, and the Overview says when there is one. Nothing is installed until you press **Install…**, and one
that does not start is undone by itself. To switch the looking off: **System** > **Online updates** > **Off**.

## New router, new password

**The easy way:** give the new router the old one's network name and password. Or, while the old network still runs, press
**System** > **Wi-Fi** > **Switch network…**.

**Too late?** After ten minutes without its network the Echo can be given a new one over Bluetooth:

1. Stand near the Echo with a PC or an Android phone, and open [improv-wifi.com](https://www.improv-wifi.com/) in Chrome or Edge. It does not work on
   an iPhone or iPad.
2. Under **Improv via BLE**, connect and choose the Echo.
3. When its ring shows that it waits, press the action button (Echo Show: both volume keys together, briefly). Press only when you have just
   connected yourself: the ring does not say whose phone it is.
4. Choose the network and type its password.

> [!NOTE]
> We have not tried this way on a real Echo in direct mode. The Echo offers it by the open standard
> [Improv](https://www.improv-wifi.com/ble/), and the Home Assistant app uses the same one ([how that goes](wiki/Setting-up-from-a-phone.md)). If you try it,
> please [say how it went](https://github.com/rafaeljabbour/echo-direct/discussions).

## Going back

Once Amazon has updated the Echo, the way in may be closed, and you may not be able to install Echo Direct again.

- **Take it off:** on the PC you installed from, with the USB cable in, run `scripts/install-system.sh --uninstall` in `~/echo-direct`. An Echo Show
  is wiped too and starts at Amazon's setup. We have not tried this from direct mode yet.
- **All as it came**, or only for now: [the original's list](echo-dot-assist.md#undo-it).
- **Echo Dot 5, Dot 4 and Echo 4** have a way of their own: [Dot 5](../devices/cannoli/README.md#going-back-to-stock),
  [Dot 4](../devices/brownie/README.md#going-back-to-stock), [Echo 4](../devices/laser/README.md#going-back-to-stock).
