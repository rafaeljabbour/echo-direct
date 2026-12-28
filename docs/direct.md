# Direct mode

The Echo answers by itself, without Home Assistant or a PC. New here? Start with [the first day](start.md).

**Set up**: [An AI](#setting-it-up) · [What it costs](#what-a-question-costs) · [Connections](#connections) · [Your phone](#your-phone) · [Several Echos](#several-echos)\
**Use**: [What it can do](#what-it-can-do) · [Alarms](#alarms) · [Lists](#lists) · [Memory](#memory) · [Live conversations](#live-conversations) ·
[Radio](#radio) · [Podcasts](#podcasts) · [Speaking speed](#speaking-speed) · [Sleep sounds](#sleep-sounds-and-the-sleep-timer) · [Your music](#music-assistant) · [Night](#at-night) · [Senses](#what-it-notices-by-itself)\
**Look up**: [When something fails](#when-something-fails) · [What leaves the Echo](#what-leaves-the-echo) · [What it does not do](#what-direct-mode-does-not-do)\
**For tinkerers**: [Automations](#from-an-automation) · [Other programs](#other-programs) · [Your own AI server](#a-server-of-your-own-needs-room) ·
[Certificates](#a-server-at-home-with-its-own-certificate) · [How it works inside](direct-inside.md)

## Setting it up

1. Open `http://<the Echo's address>:28931/` and press **Set up…**.
2. Paste a [Gemini key](https://aistudio.google.com/apikey) or an [OpenAI key](https://platform.openai.com/api-keys). One key does it all:
   hearing you, thinking and speaking. Claude also needs a speech service: OpenAI, Gemini or [your own computer](helper.md). For a first try, Gemini
   has a [free tier](#what-a-question-costs): Google may use what you say there.
3. The Echo tests it and says **Ready**.

The rest is on the **AI** page:

<details><summary>What it looks like</summary>

<img src="img/ai-page.png" width="720" alt="The AI page: who answers, hearing and speaking, what the AIs know, what the Echo can do, and your other Echos and programs">

</details>

- **More than one AI.** Give each a name, such as "smart", and say "Alexa, smart, ...". Without a name, the one with **Answers when you say no name** answers.
- **A voice for each AI**: **Change** > **Model and more** > **Voice**.
- **The others help out.** When an AI cannot answer, because it has no credit left or is down, [another one does](#when-an-ai-cannot-answer).
- **A backup.** Under **Backup speech services**, a second service hears and speaks when the first one fails. "Alexa, use home speech" and "use cloud
  speech" change which comes first.
- **Your place** is for the weather. **Instructions** say how the AIs talk, in your own words.
- **A model or voice that was retired** is replaced by a similar one of the same service, and the page says so.
- **Another wake word, or "Alexa" for your language**, is on the **Wake word** page: tap it under **Word**. Amazon's other words come with
  **Download from Amazon** on the Wake word files page. If a word's model does not load, "Alexa" listens and the page says so. More: [Wake words](wiki/Wake-words.md).
- **Switch to Home Assistant** lets Home Assistant answer instead.

**What the services' terms say.** [Google's](https://ai.google.dev/gemini-api/terms) and [Anthropic's](https://www.anthropic.com/legal/commercial-terms) say that keys are for developers and
businesses, "not for consumer use". Read them and decide for yourself. (Read on 2026-12-27.)

**Age limits.** Google wants users of its API to be [18 or older](https://ai.google.dev/gemini-api/terms), and no use in a service that people under 18 are likely to use.
OpenAI wants [a parent's consent](https://openai.com/policies/services-agreement/) for minors, [more safeguards](https://developers.openai.com/api/docs/guides/safety-checks/under-18-api-guidance) in what serves them,
and no personal data of children under 13. Anthropic has [guidelines for organizations that serve minors](https://support.claude.com/en/articles/9307344). (Read on 2026-12-26.)

### What a question costs

**About half a cent** with the suggested models, so about 4 dollars a month for 30 questions a day. Most of that is the voice: a long answer costs more.
With Claude Sonnet 5.6 a question is about 1.1 cents, with Opus 5.6 about 1.9. One that looks something up, such as the weather, asks the AI twice (a timer or the volume mostly once), and
[live conversations](#live-conversations) cost more. Gemini, once you pay for it, is nearer to one cent; on January 1, 2027 Google [doubles the price](https://ai.google.dev/gemini-api/docs/pricing) of Gemini 3.8 Flash.

**You may have paid already:** Claude Max, Ultra and Team, and ChatGPT Pro and Business, come with monthly credits for keys like the Echo's.
You claim them once: [Claude](https://platform.claude.com/docs/en/about-claude/api-credits-for-subscribers), [ChatGPT](https://developers.openai.com/api/docs/guides/chatgpt-api-credits). The other plans have none. ChatGPT's page does not say whether its services for hearing and speaking count. (Read on 2026-12-27.)

Worked out on 2026-12-26 from the prices of [OpenAI](https://developers.openai.com/api/docs/pricing) and [Claude](https://platform.claude.com/docs/en/about-claude/pricing), not from a bill.
**This month** on the Overview counts your questions; what you pay is on your account at the service. Set a spending limit there.
From twenty questions on it also says how long the first word usually takes, and how many questions got no answer and why. When one part is most of that wait (the service that hears you,
the AI or the service that speaks), it says which; ask "why are you slow?" for all of them. These are numbers only, without a word of what was said. They stay on the Echo; an AI gets them
when you ask it how the Echo is doing.

**Free:** Gemini has a free tier. It ends at a number of requests a day (300 for listening, on 2026-12-26), and Google may use what is sent there
[to improve its products](https://ai.google.dev/gemini-api/docs/pricing). With billing switched on it does not. For apps offered to people in the EEA,
Switzerland or the UK, [Google's terms](https://ai.google.dev/gemini-api/terms) allow only the paid tier.

## What it can do

Just ask; the AI picks the tool.

| | Say "Alexa, ..." |
|---|---|
| Timers | "set a pasta timer for nine minutes", "how long is left?", "five more minutes" |
| [Alarms](#alarms) | "wake me at 6:30 on weekdays", "snooze", "no alarm tomorrow", "cancel my alarm" |
| Reminders | "remind me every other Tuesday to take the bins out", "every 90 minutes until six, remind me to take my pill", "keep reminding me until I've taken it" |
| Routines | "every weekday at seven, tell me the weather and play CBC Radio One" |
| [Lists](#lists) | "put milk and eggs on the shopping list", "what do we need?" |
| [Your phone](#your-phone), once set up | "send me the shopping list", "where is my phone?" |
| [Phone calls](#phone-calls), with a phone connected for them | "call Mum", "hang up" |
| [Memory](#memory) | "remember that my sister is called Anna" |
| Your calendar, once [added](#connections) | "what's on Monday?", "remind me an hour before the dentist" |
| Weather, from [Open-Meteo](https://open-meteo.com) | "do I need an umbrella tonight?", "when does the sun set?", "what time is it in Tokyo?" |
| The web, once [added](#connections) | "who won the match last night?" |
| [Radio](#radio) and [podcasts](#podcasts) | "play some jazz radio", "play the latest Daily", "play the news", "read me Treasure Island", "what's playing?" |
| [Speaking speed](#speaking-speed) | "speak slower", "read faster", "normal speed" |
| [Sleep sounds](#sleep-sounds-and-the-sleep-timer) | "play rain for an hour", "stop in 30 minutes" |
| [Your music](#music-assistant), with Music Assistant | "play Kind of Blue in the kitchen", "what is this?" |
| Your home, with [Home Assistant](#connections) | "turn off the kitchen lights" |
| Bluetooth | "let my phone connect", "disconnect my phone" |
| [Senses](#what-it-notices-by-itself) | "is it dark in here?", "tell me when something moves" |
| [Other Echos](#several-echos), once paired | "tell everyone that dinner is ready", "drop in on the kitchen" |
| The Echo itself | "a bit louder", "what is not working?", "what is your address?" |

- **Timers, alarms and reminders** survive a restart. A reminder that came due while the Echo was off, or while no voice could say it, is said late and with its time, up to twelve hours: "Your reminder from 15:10: ...". Without a voice it rings first. A timer or an alarm with a name says it: "Your pasta timer is done".
- **A reminder until it is done**, if you ask for that: it is said again every ten minutes, five times at most, until you say "Alexa, I've done it". One that repeats begins anew the next time. "Stop" only ends the sentence. This is no medical device: do not rely on it for medicine you must not miss.
- **Repeats:** on days of the week, every other week, on a day of the month ("the 31st" is the last day of a shorter month), on the first Monday or the last Friday, every year, or every few hours, with an end if you name one. The least is 30 minutes. **Plan something…** on the Overview sets all of these but the hours and the end: say those.
- **A routine** is a request kept for later: say it, or press **Plan something…** on the Overview. It is carried out by itself, whatever was just spoken of, and each time costs what a question costs. One that you set through an [AI at home](#an-ai-at-home) is carried out by an AI at home. If the Echo cannot run it within 15 minutes, it is left out until its next time.
- **When a routine did not work**, you are told once: by the AI, which says what failed and does the rest, or by the Echo, if it was off or had no AI. In **Do not disturb** the Echo waits with that until it is over, twelve hours at most. Ask "did my morning routine work?" to hear how it went.
- **When the answer is a question**, just answer: no wake word. To switch that off, add "Never end with a question" to the **Instructions**.
- **Stop it** with "stop" or the button, or say the wake word and ask something else. A wake word that nobody meant, from the TV or the Echo's own voice, costs you nothing: when no words follow, it goes on with the sentence that was cut. After about ten minutes it stops by itself and says that there is more: "go on" continues.

### In your language

The AIs answer in the language you ask in. What the Echo says by itself, such as "your timer is done", is in your household's language: the Echo takes it from the
browser that sets it up, and **Your language** under **Hearing and speaking** on the AI page shows and changes it. Your usual AI translates those sentences
once, for the price of three or four short questions. The weather looks for towns in that language, so "Wien" is Vienna, and a Show's date follows it.

It does not bind what the Echo hears: with no **Language** under **Listening**, everybody at home can ask in their own. An Echo that was set up before this
existed keeps speaking as it did, unless the browser that saves next is in the language of the country the Echo is in; until then, choose it there.

### Lists

They are on the Overview, with a tick box for each thing. That page opens at home only: before you go, say "send me the shopping list" ([your phone](#your-phone)). A list is there as long as something is on it. All lists together have room for
200 things, and paired Echos share them.

### Your phone

"Alexa, send me the shopping list", "send that address to my phone", "where is my phone?"

**Set it up:** **AI** > **Your phone** > **Set up…**. Install the free app [ntfy](https://ntfy.sh) on the phone, type in the name that the page shows, press **Save**, and a
test comes. No account is needed. Several phones can use the same name.

**So that a muted phone rings too**, switch this on in the ntfy app's settings:

- **iPhone** (ntfy 1.9 or newer): **Critical alerts for max priority**. It makes a sound once.
- **Android**: **Keep alerting for highest priority**. It rings until you dismiss it.

We have not tried this on phones here; it is from ntfy's documentation.

- **Tell me when nobody stops an alarm or a timer** (off at first) sends a text when a ring ends by itself, or when a [reminder until it is done](#what-it-can-do) was said five times for nothing. It is a hint, not a safeguard: without power or the internet nothing comes.
- **"Sent" means that the server took the text**, not that the phone showed it. ntfy.sh takes 250 texts a day for free, of about 4,000 letters each.
- **Look at a link before you open it.** Something the AI reads, such as a web page, could try to have a text sent. It can only go to your own phone.
- **A server of your own**: **I have an ntfy server of my own**. For an iPhone it needs `upstream-base-url: "https://ntfy.sh"`, or texts [can take hours](https://docs.ntfy.sh/config/#ios-instant-notifications).

### Alarms

"Alexa, wake me at seven", or **Plan something…** > **Wake me** on the Overview.

- **It rings until you end it**: "Alexa, stop", the action button, or **Stop** on the Overview. While it rings, "be quiet", "off" and what [your language](#in-your-language) says for them end it too, without the internet. After an hour it stops by itself.
- **"Snooze"** is nine minutes, or as long as you say. Snoozed or turned off, an alarm that repeats comes again at its own time.
- **It starts softly** and is at full volume after half a minute, at 60 at least, even when the Echo is turned down. To choose that volume: **Sound** > **Separate volumes**.
- **It can wake you with the radio**: "wake me at seven with CBC Radio One". If nothing is heard of the station for ten seconds, the alarm sound rings instead.
- **It rings without the internet too**, and in Do not disturb.
- **An Echo Show's clock shows the next one**: a bell and its time under the date, with the day if it is more than a day off. After "no alarm tomorrow" it is the one that rings after that. The clock is [**Clock when idle**](wiki/Echo-Show.md#clock-when-idle).

> [!IMPORTANT]
> **A power cut can stop it.** After one, the Echo needs the internet once to know the time. Until then no alarm rings. For a flight, set a second alarm.

### At night

**Features** > **Night mode**: softer answers, no wake sound, no Drop In and, if you like, a dimmer ring and screen, between two times. Timers and alarms ring as loud as by day.
[More](wiki/Night-mode.md).

For once: "speak quietly until seven", "be quiet for an hour". Then the volume goes back by itself, unless somebody changed it meanwhile. Timers and alarms ring as loud as before.

**Do not disturb**: "leave me alone until tomorrow at eight", and "you may talk again". The Overview shows until when. Timers, alarms and reminders still come. To hear nothing of your coding agents alone: [Quiet for a while](wiki/Coding-agents.md#quiet-for-a-while).
"No beep until seven" does the same for the wake sound.

**The microphones off**: "stop listening for an hour", "stop listening until six". The light turns red, and at that time the Echo listens again by itself. Without a time they stay off until you switch them on by hand, as no voice can: **Mute** on the Overview, or the [microphone button](wiki/Buttons.md#the-microphone-button) pressed twice, slowly. While something rings, the Echo itself still listens for "Alexa, stop"; only the button cuts the microphones off for real.
Timers and alarms still ring, and "Alexa, stop" ends them. "Mute" is something else: it turns the sound off, and the Echo goes on listening.

### Phone calls

Switch on **Features** > **Phone calls over Bluetooth**, say "let my phone connect" and pick the Echo in the phone's Bluetooth settings (a phone paired before has to be paired again). Say "remember that Mum's number is …" once, then "call Mum": the phone dials, and you talk through the Echo until "hang up".
Any other number is read back to you first. The Echo cannot see the phone's contacts, a routine cannot call, and numbers you tell it go to your AI as all of its [memory](#memory) does. Which Echos can do it: [Phone calls](wiki/Phone-calls.md#which-echos).

**This is no way to call for help.** It needs the phone nearby and charged, Bluetooth, the internet and an AI that understands you, and any of them can fail. In an emergency use a telephone.

### Memory

**What it remembers** goes along with every question, to whichever AI you ask: do not tell it what no service should know. See and delete it under **What the AIs remember** on the AI page, or
say "forget my sister's name". There is room for 40 things, and paired Echos share them.

**It also notices things by itself.** After a conversation, the AI you spoke with last gets your words once more and may keep a lasting fact, such as a name or a taste. It is told to
leave out health, money and passwords. It does not know who spoke, so what a guest says can be kept too. This costs one more small question for each conversation.

**Past conversations** stay on the Echo for 30 days, up to 600 questions. The AI looks something up in them only when you ask: "what was that restaurant you told me about yesterday?"

**"What was that?"** or "what did I miss?" tells the last ten things an Echo said or rang for by itself: reminders, timers, announcements, routines, what a coding agent said. It also knows how each step of a routine ended, and what was missed. They are kept for a day, in memory only, and go with the past conversations.

Noticing and past conversations are on at first, each with a switch under **What the AIs remember**. Switching off past conversations deletes them.

### An AI at home

**What you say to an AI on a server of your own stays at home.** With another AI in the cloud beside it, the one in the cloud gets nothing of that conversation: not with its next question, not from
the past ones, not through another Echo, and not as a routine. Nothing is noticed by itself in it either, since every AI gets the notes; with every AI at home it is. What you *ask* to be remembered, lists
and reminders go to every AI, and names of timers to the service that speaks.

## Live conversations

With Gemini or OpenAI you can just talk, back and forth and without the wake word, and interrupt.

**Set it up:** **Change** at that AI, and switch on **Talk live**. **Say** that you want to talk, in your own words and language: "Alexa, talk to Gemini", "let's talk about space",
"parle avec Gemini". Your usual AI understands it and hands over, which takes about a second. **End it** with "stop", the button or a goodbye. It also ends after 20
seconds of silence, and after ten minutes at the latest.

> [!IMPORTANT]
> While it runs, **everything the Echo hears goes to that provider**, and it costs more than questions do. The ring is lit all the time.

- **Always** makes every question to that AI a conversation. If that is your usual AI, begin with another one's name to reach that one: "ChatGPT, let's talk". **A wake word of its own** leads straight into one; one AI can have it.
- Claude has no such service.
- We have tried it with both services on one Echo 2, not on other models yet. [How it is built](live.md).

## Several Echos

Paired, only the Echo that heard you best answers, and the AIs can use the others.

**Pair them:** hold Volume up and Volume down together for 2 seconds on the Echo that the **Echos** page names first, then within two minutes on the other. The Bluetooth "connected" sound
means that it worked. Pair a third one with any of them. An Echo Input has no volume buttons: it can be paired only through Home Assistant.

> [!IMPORTANT]
> Pair on a network you trust. In those two minutes somebody else on it could join too, and then listen in with a Drop In or replace your AIs. Look at the **Echos** page
> afterwards: it should show no Echo you do not know. To have every Drop In wait for a press: **Drop In answers** > **After the action button**. [More](SECURITY.md#arbitration-between-echos).

**Give each its room:** press **Add a note** under its name and write "Kitchen". The AI is told it too, also with one Echo alone, so that "turn off the light" can mean the light in that room.

**Copy the AIs and keys:** **AI** > **Your other Echos** > **Copy…** replaces what the others have on that page. For all other settings there is **Compare & copy**.

| Say "Alexa, ..." | |
|---|---|
| "tell everyone that dinner is ready" | the others say it aloud, but for those in **Do not disturb** |
| "set a timer for nine minutes in the kitchen", "turn the bedroom down", "play jazz in the kitchen" | it happens there |
| "how long is left on the kitchen timer?" | any Echo knows what is set in every room, and the Overview shows it under the room's name. One that is off, or older, is said to be so |
| "drop in on the kitchen" | you talk to whoever is there ([more](wiki/Drop-In.md)) |

Keep them all on the same version. We have tried two, an Echo 2 and an Echo Show 8 (1st gen); three and four only as programs on a PC. More: [Several Echos](wiki/Several-Echos.md).

## Radio

"Play some jazz radio", "play CBC Radio One", "next station", "save this station". No account: the stations come from the free directory [Radio Browser](https://www.radio-browser.info).
Favorites and a search are under **Radio & podcasts** on the AI page.

It plays MP3, which most stations send, and AAC if the Echo's own software can. Then the stations of the BBC and other broadcasters that send HLS play too. Ogg, Opus, FLAC and television do not play, and some stations are blocked outside their country.

## Podcasts

"Play the podcast 99% Invisible", "back thirty seconds", "the episode before", "go on where I was". No account: shows are found in [Podcast Index](https://podcastindex.org).

- **"Play the news"** asks once which news podcast you want. To change it, say "from now on, the news is ...".
- The Echo keeps your place in the last 20 shows. Another Echo does not know it. Where a service puts new advertisements into the file, it can be off by their length.
- **"Read me Treasure Island"** reads a book from [LibriVox](https://librivox.org), one chapter after the other, and goes on where you stopped. These are books old enough to be free to all, read by
  volunteers, most of them in English: not Kindle, not Audible. Where a title is there in several languages, the one you ask in comes first, and the AI can tell you the others.
- It plays MP3 only. Shows with pictures, and those only in one company's app, do not play.

## Speaking speed

"Speak slower", "read faster", "one and a half times", "normal speed", or **AI** > **Hearing and speaking** > **Speaking speed**: from half the speed to two and a half times. The voice does not get higher or lower.

- **One speed for all that is spoken**, whichever service the voice comes from: answers, reminders, live conversations, podcasts and audiobooks. Music, the radio and calls stay as they are.
- An answer changes with its next piece, a podcast or book at once. "Back thirty seconds" is thirty seconds of the episode, and a sleep timer counts real minutes.
- **Each Echo has its own**, also for what another one announces there. "Speak slower in the kitchen" changes the kitchen's.
- In a live conversation with Gemini that you interrupt, Gemini may be wrong about how much of its answer you heard: it reckons that itself, at normal speed.

## Sleep sounds and the sleep timer

"Play rain", "white noise for an hour". There are white, pink and brown noise, rain and the sea, made on the Echo: they never repeat.

**"Stop in 30 minutes"** fades out whatever plays, also the radio or a phone. "Play on without a timer" takes it back.

## What it notices by itself

**AI** > **Senses** has the switches. Light and Wi-Fi strength are always on; the rest is off at first.

| | |
|---|---|
| Wi-Fi motion | somebody walks between the Echo and the router. It does not see people who sit still, and is sometimes wrong |
| Ultrasound motion, room temperature | only on the Echos that have them |
| Sound detection | smoke and CO alarms, breaking glass, barking, a crying baby, snoring, coughing, running water, beeping appliances |

The Echo says aloud when it may have heard a smoke or CO alarm or breaking glass, and texts [your phone](#your-phone) if that is set up. It cannot listen while it plays something itself, or with the microphones off.

> [!WARNING]
> This is **not a safety device**. It can miss an alarm, be wrong or be offline. Keep real smoke and CO alarms.

## Music Assistant

[Music Assistant](https://www.music-assistant.io) plays Spotify, other services and your own files on the Echo. Two steps:

1. **It finds the Echo** and asks for a token: **Music & Bluetooth** > **Pair with Music Assistant** > **Show token**. Whoever has it can play music on the Echo.
2. **To ask for music by name**, open your profile in Music Assistant, then **Long-lived tokens** > **Create**. Paste it under **Music & Bluetooth** > **Music by name** > **Connect…**.

Then say "play some jazz in the kitchen", "play it here too", "move it to the living room", "skip". The rooms are the names of the speakers in Music Assistant.

## Connections

**AI** > **Connections** lets the AIs use other services.

> [!IMPORTANT]
> Connect only what you trust, and switch off the tools you would not want used by mistake. A text in a service, such as a calendar entry, could still make the AI do something.

**Home Assistant** (2025.12 or later), for lights, the TV and more:

1. In Home Assistant: **Settings > System > AI**, and **Enable** at Model Context Protocol. In older versions: **Settings > Devices & services > Add integration > Model Context Protocol Server**.
2. Click your name at the bottom left, then **Security** and **Create token**. The token can do what its user can: a user made for the Echo, without administrator rights, is safest.
3. **Settings > Voice assistants > Expose** says which devices the Echo may control. Think twice about locks, garage doors and alarms: whoever the Echo hears can ask for them, a voice on the TV too.
4. On the AI page: **Connect Home Assistant**, its address and the token.

**Web search:** press **Add web search…**. It is free and needs no key, up to a limit. The search words, and the addresses of pages it reads, go to [Exa](https://exa.ai), a search company in the United
States, which uses them to improve its products and [to train its models](https://exa.ai/privacy-policy). If it says that you ask too often, put in a key of your own from Exa with **Change**.

**A calendar:** press **Add a calendar…** and paste its secret address from Google, Outlook or iCloud; the window says where to find it. The AIs can look, not write. **Whoever has that address can read the
calendar.** If it got out, make a new one where you found it.

**Anything else that speaks MCP** over HTTP, up to four services. The AIs are told at most 40 tools or 24 kB of them, and fewer make quicker and cheaper answers: each has a switch.

**What a service says of its tools goes along** with each question, as with Home Assistant: how to name a room, and which devices it lets the Echo control. That is about 550 tokens with 10 devices. Of a
long text the AI gets 4 kB, its beginning and its end: with 300 devices about 35 of them (1,200 tokens), and it looks up the others when it needs them. Exposing only what you ask for by voice makes answers cheaper.

### A table on the screen

For those who write such a service: a tool that also returns a small table as `structuredContent` gets a card on an Echo Show. The AI is told the text in `content`, as before.

```json
{"content": [{"type": "text", "text": "The front door is open."}],
 "structuredContent": {"doors": [{"door": "Front", "state": "open", "attention": true}, {"door": "Back", "state": "closed", "attention": false}]}}
```

One list, of objects with one or two texts or numbers each, shown in the order you write them. A `true` in a row colors it. The names of the fields do not matter. The title is the tool's `title`, else the
connection's name. Twelve rows, one line each; the card says how many more there are. Any other shape is no card.

### Several programs with the same tools

For those who write a program that connects itself, as the one for [coding agents](wiki/Coding-agents.md) does: where it runs on several computers, the AIs get each tool once if the tool says
in its `_meta` how to tell whose a call is.

```json
{"name": "answer", "inputSchema": {"type": "object", "properties": {"number": {"type": "integer"}}}, "_meta": {"echo-direct/goes-by": "number"}}
```

- **The name of an argument:** the call goes to the program whose `enum` for it has the value, else to the one in whose words the Echo said that name or number aloud in the last half hour (its `say`). Not known, or true of
  several: the AI is told to ask the user, and passes the program's name as `at`.
- **`""`:** all are asked at the same time, with the same arguments, and the AI gets what each one tells. An answer has 15 seconds.
- **Send the next `wait` at once, also while you work on an answer.** A program that does not come back for five seconds counts as asleep, and its answer is no longer waited for.
- The tools have to be the same but for that `enum`, their descriptions too. Services under Connections never take part.

## Other programs

**AI** > **Other programs** > **Switch on…** lets a program use the Echo: speak, set timers, alarms and reminders, play the radio, change the volume, ask the weather and the senses, and announce at
your other Echos. It cannot hear the room, start a Drop In, set a routine or anything that comes again by itself, or reach your phone, your lists or your connections.

**The token is the key to all of it.** It goes over your network unencrypted, so do not open the port to the internet. **New token…** ends the old one.

Claude Code, Codex or OpenCode: **AI** > **Coding agents** gives you one line to paste: [Coding agents](wiki/Coding-agents.md). Any other program can [connect itself](direct-inside.md#a-program-that-connects-itself) the same way.

### From an automation

Home Assistant, Node-RED or a script has the Echo speak with one request.

1. On the Echo: **AI** > **Other programs** > **Switch on…**, and copy the token. It is shown once.
2. In Home Assistant's `secrets.yaml`, with your token:

   ```yaml
   echo_token: "Bearer echo_0123456789abcdef0123456789abcdef"
   ```
3. In `configuration.yaml`, with your Echo's address. Then restart Home Assistant once.

   ```yaml
   rest_command:
     echo_say:
       url: "http://192.168.1.50:28931/mcp"
       method: post
       headers:
         Authorization: !secret echo_token
       content_type: "application/json"
       payload: >-
         {"jsonrpc": "2.0", "id": 1, "method": "tools/call",
          "params": {"name": "say", "arguments": {"message": {{ message | to_json }}}}}
   ```
4. Use it in an automation. The message may be a template, and has at most 300 letters:

   ```yaml
   automation:
     - alias: "The washing machine is done"
       triggers:
         - trigger: state
           entity_id: binary_sensor.washing_machine
           from: "on"
           to: "off"
       actions:
         - action: rest_command.echo_say
           data:
             message: "The washing machine is done."
   ```

The Echo says it as soon as it is free. Give it a fixed address in your router. A wrong token is status code 401 in Home Assistant's log. With **Do not disturb** on, nothing is said and the
log does not show it: to know, add `response_variable: echo` to the action, and `echo.content.result.isError` is true.

**With curl:**

```sh
curl http://192.168.1.50:28931/mcp -H "Authorization: Bearer echo_0123456789abcdef0123456789abcdef" -d '{"id": 1, "method": "tools/call", "params": {"name": "say", "arguments": {"message": "Dinner is ready."}}}'
```

**With Node-RED:** an *http request* node with POST, the same address, bearer authentication with the token, and the object after `-d` as `msg.payload`.

Other tools go in place of `say`, such as `set_timer` with `{"seconds": 600, "label": "pasta"}`. The method `tools/list` lists them.

### For those who write programs

MCP over Streamable HTTP without sessions, versions 2026-07-28, 2025-11-25, 2025-06-18 and 2025-03-26. Every request needs an `id`.

## What an Echo Show shows

What you said, the answer and running timers. Beside the answer is a card with the weather, your list, your calendar or [what a connected service found](#a-table-on-the-screen). Reminders and routines show theirs too. **Speech on screen** switches off words and cards, **Timers on screen** the timers.
An Echo that was set up before this came keeps what it had.

## What direct mode does not do

- The settings page is in English only.
- Playing from an address and the Bluetooth proxy need Home Assistant's own connection.

## A server at home with its own certificate

The page says **Not trusted** when a server of yours made its `https://` certificate itself. The Echo sends it nothing until you trust it.

1. Press **Look at it…**, and compare the fingerprint with your server's. **How to compare it** has the command.
2. Press **Trust it**.

- **It shows another certificate later?** Trust it only if you renewed it. If not, something else may be answering in place of your server.
- **It is offered only at home**: for a private address such as `192.168.1.20`, or a name such as `nas` or `nas.local`. A Tailscale address (`100.…`) is not offered.
- **Trusted certificates** lists them, and **Stop trusting…** takes one back, on this Echo only.

## A server of your own needs room

With every question go about 4,000 tokens of instructions and tools, more with [connections](#connections). Many servers start with less room: Ollama takes [4,096](https://docs.ollama.com/context-length) on
a computer with less than 24 GB of graphics memory, and with many models then answers without its instructions or tools, and does not say so.

If **Test** says **Too little room**, give the model 16,000 tokens or more. It then needs more memory.

| | |
|---|---|
| Ollama | **Context length** in the app's settings, or `OLLAMA_CONTEXT_LENGTH=16000` |
| LM Studio | **Context Length** when the model is loaded |
| llama.cpp | `--ctx-size 16000` |
| vLLM | `--max-model-len 16000` |

## When something fails

The Echo says why, and the AI page keeps the reason. Or ask: "What is not working?"

| The Echo says | What to do |
|---|---|
| "can't reach ..." | the server is off, or the Echo is offline |
| "... shows a certificate that I can't check" | [look at it and trust it](#a-server-at-home-with-its-own-certificate), if it is yours |
| "... doesn't accept its key" | the key is wrong or was deleted: make a new one |
| "... has no credit left, or has reached its spending limit" | top up, or raise the limit, at the service |
| "... is getting too many requests" | wait a minute |
| "... doesn't know the model" | pick another one with **Change** |
| "... is having trouble right now" | the service is down: wait |
| "... took too long to answer" | a cloud service has 30 seconds to begin, a computer at home three minutes in all |
| "... ran out of room before it had an answer" | ask something shorter, or [give your server more room](#a-server-of-your-own-needs-room) |
| "There is more, but I stop here. Ask me to go on." | say "go on" |
| "I don't know what time it is yet" | wait a moment. If it stays so, the Echo cannot reach a time server |
| "My AI service has no credit left...", "...doesn't accept its key", "I can't reach my AI services", "I can't answer right now" | the service that speaks failed too, so the Echo says why with sound that it kept from its voice. The page names the service |
| two falling notes, no voice | the speaking service failed, and its voice never worked on this Echo: the page has the reason |

### When an AI cannot answer

With more than one AI set up, the next one on the page answers in its place. At the end of that answer you hear once who it was and why: "This answer came from ChatGPT. Claude has no credit left, or has reached its
spending limit. Please check its billing page." The AI page keeps the reason until Claude works again.

- **The next questions go straight to the other one.** After a minute the first AI is asked again (at once, where it only did not take that one question), after ten where only you can help (no credit, a wrong key), and at once when you change its key or model, or press **Test**.
- **Nothing is done twice.** When the first AI has done something already, such as setting a timer, or some of its answer was said, no other one begins anew.
- **"Ask Claude ..." asks only Claude**, also when you answer something it asked. If it cannot answer, you hear why.
- **What is for an AI at home never goes to one in the cloud.** An AI at home does help out one in the cloud. Over `http` it then answers, sets timers and plays music, but keeps nothing for good and uses no
  connected service, such as Home Assistant: [nothing proves that it is yours](SECURITY.md). Say its name, or give it [a certificate](#a-server-at-home-with-its-own-certificate), and it can do all.
- **It costs what the other AI costs**, at its own service, as if you had asked it by name. There is no switch: if you do not want an AI to help out, remove it from the page.
- Not for live conversations. Routines are helped out, too.

- **It cuts you off while you think?** **Voice** > **End of request heard on the Echo**: **Relaxed** waits 1.25 seconds, **Take your time** 2.5, in place of 0.7. Every answer comes that much later.
- **"I started on that, but couldn't finish"**: something was done already. Do not repeat it; the next question knows what.
- **One question takes much longer now and then?** The log has a line with `direct: slow:` that says which step it was. Packets sent again point to a weak Wi-Fi.

## What leaves the Echo

| What | Goes to | When |
|---|---|---|
| Your voice | the service for listening, or the backup if you set one up | when you say the wake word (which goes along) or press the button, and only when a voice was heard (a TV's counts). A minute at most. When you pause and go on it is sent anew, up to four times for one question |
| The names you may say: of your AIs, connected services and what they call things (a coding agent's projects), other Echos, lists, Music Assistant's speakers, favorite stations. At most 100 | the same service, so that it hears "shop" and not "chat": OpenAI, Gemini, ElevenLabs (which charges about a quarter more for it), Mistral, Groq, Together. No other server, and none at home | with your voice |
| Your question, with the time, your town, the Echo's note, how the speaker is just then (its volume, whether something plays or rings, Do not disturb, and that a connected computer had it ask you something: which computer and what kind, not what; no other names), what it remembers, the names of your lists, other Echos and connected tools, what connected services say of the use of their tools (with Home Assistant that has the names of the devices and rooms you expose), and the last half hour's questions and answers | the AI you asked, also when another one gave those answers; and [the one that answers in its place](#when-an-ai-cannot-answer), when it cannot. What you said to an [AI at home](#an-ai-at-home) goes to no AI in the cloud, and what a connected service or a calendar told is not sent again | each question |
| What a tool found: a list, calendar events (name, place and time, not notes or guests), the states of your devices, what the senses noticed | the AI you asked | when it uses that tool |
| Your own words of a conversation, once more | the AI you spoke with last | after the conversation; [can be switched off](#memory) |
| What the Echo says by itself, such as "your timer is done", without names | your usual AI, [to translate it](#in-your-language) | once for a language other than English |
| The answer, and the names of timers, alarms and reminders | the service for speaking | when they are said |
| Four sentences of the Echo's own, without names: why it cannot answer | the service for speaking. Their sound stays on the Echo | once for a voice and a language, while nobody talks |
| **All the sound of the room**, and how the speaker is, as with a question | the provider of a [live conversation](#live-conversations) | while it runs |
| The town asked for, and the two letters of your language | Open-Meteo | the weather |
| Search words and the addresses of pages | Exa | web search |
| Search words, your country, the station you start | Radio Browser. The station sees your internet address | radio |
| Search words | Podcast Index, which says it deletes its logs after 90 days. The show's servers see your internet address and the episode | podcasts |
| The title asked for | LibriVox. The Internet Archive, which has its recordings, sees your internet address and the chapter | books |
| The words you ask for | your Music Assistant, and the services you use in it | music by name |
| What the AI asks a connected service for | that service | when it uses it |
| Texts to your phone | the ntfy server, which can read them and keeps them for a while (ntfy.sh: twelve hours). So can whoever knows the address | when one is sent |
| This Echo's version, and your internet address as on any website | GitHub | once a day, for a new version (**Online updates** > **Off** ends that) and for the suggested models |
| A sign-in to your Amazon account | Amazon, only if you press **Download from Amazon** for another wake word | until you press **Sign out** there; the wake word stays |
| The Echo's internet address | where the plugins' list is (GitHub) | once a day, only with **Plugins** on (off by default) |
| Your key, and nothing else | each service you set up | about once a day, for its list of models |

**What stays on the Echo:** past conversations, favorite stations and your places in podcasts, but for what an AI looks up in them. Sound detection keeps and sends no audio. A Drop In, announcements and copies go
straight from Echo to Echo, encrypted. Paired Echos share lists and memory the same way. With your AIs and speech at home, your questions stay in your home, but for what a tool looks up outside.

**Your keys** go only to their own service, are never logged, and the page never shows them again. But they are in a file on the Echo: before you sell it or give it away, reset it
to factory settings. If it was stolen, delete the keys at their services, and make new calendar and phone addresses.

**`http://` is unencrypted**, your key and voice too. The Echo takes such an address only within your own network.

**The time** comes from pool.ntp.org without proof of who answers: somebody who can answer in its place sets the Echo's clock, and with it which certificates count as valid.

## Under the hood

Moved: [Direct mode inside](direct-inside.md).
