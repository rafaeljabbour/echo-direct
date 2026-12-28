# The first day

From an Echo in a drawer to one that answers. You need no Home Assistant for it, and can [connect yours](direct.md#connections) later.

[Install](#install) · [Give it an AI](#give-it-an-ai) · [Say something](#say-something) · [Your coding agents](#your-coding-agents) · [Make it yours](#make-it-yours) · [A second Echo](#a-second-echo) ·
[Updates](#updates) · [New router, new password](#new-router-new-password) · [Going back](#going-back)

## Install

1. **Find your model number** in [the list](../README.md#supported-echos). Do not plug the Echo in to try it: on Wi-Fi it may update itself.
2. **Open its unlock thread** from that list and read the first post before you buy a cable or an Echo: which Echos still open, and what you need for it. A used Echo
   was most likely updated until the day it was unplugged. The Echo Dot 5, Dot 4 and Echo 4 have steps on their own page instead, and no guided setup.
3. **Run the command** under [Install](../README.md#install) on the Linux PC. It sends you to the forum thread for the unlock, waits, and does the rest.
   If you have never used a command line, have somebody with you who has.
4. **Keep the folder** `~/echo-direct`, or at least `secrets/update.key` in it: without that key the PC cannot update the Echo.

### What happens, in this order

| | Who | |
|---|---|---|
| 1 | the installer | asks which Echo you have and gets its tools |
| 2 | **you** | download one Fire OS file in the browser, from the page it names |
| 3 | **you** | connect the Echo to the PC, as it says |
| 4 | **you** | unlock the Echo as its forum thread says. The installer waits |
| 5 | the installer | puts that Fire OS on the Echo |
| 6 | **you**, but not on an Echo Show 5 or a first Echo Show 8 | one more file from the thread, for root |
| 7 | the installer | asks for your Wi-Fi and does the rest. Then the Echo has a settings page |

If you stop, the same command goes on where you were.

### From a live USB stick

The stick forgets everything when the PC restarts, so finish in one go.

**Not an Echo Show?** You need no second drive: run the command as it is, and press Enter when it warns you. Before you shut down, copy `secrets/update.key` from the
folder `echo-direct` to another stick. Updates from the Echo's own page work without that file; updating it from a PC does not.

**An Echo Show** takes about 7 GB. Plug in a second drive, format it as Ext4 (in Ubuntu: the program **Disks**; it erases the drive), and put its place into the command:

```sh
curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | ECHO_DIRECT_DIR=/media/<the drive>/echo-direct bash
```

### From echo-dot-assist

No unlock, no cable and no PC. Your settings stay, and Home Assistant goes on answering until you add an AI on the **AI** page and press **Answer directly…**.

1. On the Echo's settings page, search for **Where software comes from**. At **Updates** press **Change…** and enter:

   | | |
   |---|---|
   | Repository | `https://github.com/rafaeljabbour/echo-direct` |
   | Your signing key | `95d230b71d99df04ddcacbd2711bc6633da3cf1289e09c215c9a33a42e6b2250` |

2. Press **Save**, then **Trust it**, then the action button on the Echo. The page now warns in red: from here on our key can install software on your Echo. It is [this one](../keys/release.pub).
3. Set **Online updates** to **Release** and install the update in Home Assistant. Is none offered? Then your Echo runs something newer than our last release: wait for the next one, or
   take the way below.

Without Home Assistant, or with an older version that has no such setting: run the [update command](#updates) on the PC you set the Echo up from. It finds the key in `~/echo-dot-assist`
(elsewhere: put `ECHO_DOT_ASSIST_DIR=/your/folder` before `bash`).

To go back to the original, run `DEVICE=<model> scripts/ota-push.sh <the Echo's address>` in your old folder (the model's short name:
`radar`, `donut`). Did you change over on the page? Then press **The project's** at **Where software comes from** afterwards: the original remembers our address and key.

## Give it an AI

1. Open `http://<the Echo's address>:28931/`, the address the setup showed, on a phone or PC in the same network.
2. To log in, press the Echo's action button, the one with the dot. On an Echo Show press both volume keys together, briefly.
3. Press **Set up…**, choose a service, make a key there and paste it. For a first try, Gemini has a free tier that needs no billing.

| Service | What it costs | Also needs |
|---|---|---|
| Gemini | [a free tier](https://ai.google.dev/gemini-api/docs/pricing) with a daily limit; what you say there may be used to improve Google's products, and people may read it | nothing |
| OpenAI | by use, apart from ChatGPT ([Pro and Business include some](direct.md#what-a-question-costs)): set up billing there first | nothing |
| Claude | by use, apart from a Claude subscription ([Max, Ultra and Team include some](direct.md#what-a-question-costs)) | a speech service: OpenAI, Gemini or [your own computer](helper.md) |
| Your own server | nothing | the same |

Where you pay, a question costs [about half a cent](direct.md#what-a-question-costs). Set a spending limit at the service.

Google's and Anthropic's terms say that their keys are not for consumer use, and Google wants you to be 18 or older:
[what the terms say](direct.md#setting-it-up).

## Say something

At **Ready**, say "Alexa, why is the sky blue?". Then "Alexa, set a timer for ten minutes". [More to say](direct.md#what-it-can-do).

The Overview asks once whether the AIs may search the web. The search words then go to [a search company](direct.md#connections).

It does not answer? The Overview says what is wrong, and [this table](direct.md#when-something-fails) what to do.

## Your coding agents

On the computer where the agent runs, open the same page: **AI** > **Coding agents** > **Connect a coding agent…**. Paste the line it shows into a terminal and say yes.
Start the agent anew, then say "Alexa, what are my agents doing?". [What else you can say](wiki/Coding-agents.md#what-you-can-say).

## Make it yours

On the **AI** page:

- **Your place**: your town, for the weather.
- **Who answers**: add a second AI with a name, such as "smart", and say "Alexa, smart, ...".
- **Connections**: [Home Assistant, web search or a calendar](direct.md#connections).

**Children or guests in the house?** Holding the action button for 10 seconds erases everything. **Voice** > **Action button** switches that off.

## A second Echo

1. On the same PC: `scripts/setup.sh --restart` in the folder `~/echo-direct`.
2. Pair the two on the **Echos** page: hold both volume buttons for 2 seconds on one, then on the other ([more](direct.md#several-echos)).
3. On the first one: **AI** > **Your other Echos** > **Copy…**. The second then has the same AIs and keys.
4. Press **Add a note** under each Echo's name and write its room, "Kitchen". The others call it that.

## Updates

The Overview says when there is a new version. Nothing is installed until you press **Install…**, and one that does not start is undone by itself. To stop the daily look:
**System** > **Online updates** > **Off**.

Or update from the PC you installed from. An Echo set up before 2026-12-26 needs this once:

```sh
curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | bash -s -- update <the Echo's address>
```

Your settings stay.

## New router, new password

**The easy way:** give the new router the old one's network name and password. Or, while the old network still runs, press
**System** > **Wi-Fi** > **Switch network…**.

**Too late?** After ten minutes without its network the Echo takes a new one over Bluetooth:

1. Near the Echo, open [improv-wifi.com](https://www.improv-wifi.com/) in Chrome or Edge, on a PC or an Android phone. It does not work on an iPhone or iPad.
2. Under **Improv via BLE**, connect and choose the Echo.
3. When its ring shows that it waits, press the action button (Echo Show: both volume keys together, briefly). Press only when you have just
   connected yourself: the ring does not say whose phone it is.
4. Choose the network and type its password.

> [!NOTE]
> We have not tried this on a real Echo in direct mode. [Say how it went](https://github.com/rafaeljabbour/echo-direct/discussions). The Home Assistant app can do it
> too: [how](wiki/Setting-up-from-a-phone.md).

## Going back

Once Amazon has updated the Echo, you may not be able to install Echo Direct again.

- **Take it off:** on the PC you installed from, with the USB cable in, run `scripts/install-system.sh --uninstall` in `~/echo-direct`. An Echo Show
  is wiped too and starts at Amazon's setup. We have not tried this from direct mode yet.
- **All as it came**, or only for now: [the original's list](echo-dot-assist.md#undo-it).
- **Echo Dot 5, Dot 4 and Echo 4** have a way of their own: [Dot 5](../devices/cannoli/README.md#going-back-to-stock),
  [Dot 4](../devices/brownie/README.md#going-back-to-stock), [Echo 4](../devices/laser/README.md#going-back-to-stock).
