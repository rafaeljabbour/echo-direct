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

New here? [The first day](start.md) has the way from the install to the first question, a new router and going back.

## Setting it up

Everything is on the **AI** page of the Echo's settings page, `http://<the Echo's address>:28931/#/ai`. What is needed
every day comes first; the rest is folded, with its state beside the heading.

**The quickest way: one key.** On the **Overview** press **Set up…**, put in an [OpenAI key](https://platform.openai.com/api-keys)
or a [Gemini key](https://aistudio.google.com/apikey) and save. It is used for hearing you, thinking and speaking. The Echo tests each once and
says **Ready**. OpenAI and Claude bill for what you use, apart from a ChatGPT or Claude subscription. With Claude you also need a speech service: OpenAI, Gemini, or [your own computer](helper.md).

**Without paying:** Google has a free tier for Gemini. It ends at a number of requests a day (for listening 300, on 2026-12-26), and Google
may use what is sent there [to improve its products](https://ai.google.dev/gemini-api/docs/pricing). With billing switched on at Google it does not.

**How old one has to be:** Google wants users of its API to be [18 or older](https://ai.google.dev/gemini-api/terms), and no use in a service that is meant for people under 18 or that they are likely to use.
OpenAI wants [a parent's consent](https://openai.com/policies/services-agreement/) for minors, [more safeguards](https://developers.openai.com/api/docs/guides/safety-checks/under-18-api-guidance) in what serves them, and no personal data of children under 13.
Anthropic has [guidelines for organizations that serve minors](https://support.claude.com/en/articles/9307344). (Read on 2026-12-26.) An AI on a server of your own has no such terms but its model's.

- **Who answers**: the first one answers when no name is said; to choose another, tick **Answers when you say no name** under its **Change**. The others answer to their **names**, said at the start
  of a request ("Alexa, smart ...", "Alexa, ask smart ..."). A name may be several words, and an AI may have several.
- **Service**: OpenAI, Claude, Gemini, or any server with an OpenAI-style API (Ollama, LM Studio, vLLM and others). A new AI
  gets the service's usual model, a title and a name; **Model and more** changes them.
- **Listening** and **Speaking**: OpenAI, Gemini, or a server with OpenAI's older audio API (`/audio/transcriptions`, `/audio/speech`), as
  [your own computer](helper.md) has it. A minute of speech costs about 3 cents at OpenAI (measured on 2026-12-26) and 2 at Gemini (its price
  from January 2027).
- **Models and voices are picked from a list**: first the suggested ones, then the other models the service itself says it has, the newest first and
  with the day it ends, where the service tells. **Another model** finds the rest, or takes any name you type. Until a key is saved, only the
  suggested ones are there.
- **A voice for each AI**: under **Change** > **Model and more** > **Voice**, so that you hear who answers. Without one an AI speaks with the voice of
  **Speaking**. A backup service has voices of its own, so there is a second field for it. **Live voice** is the one for live conversations.
- **A model or a voice that is retired silences nobody.** Where the service does not have what is set, the Echo takes one it has and
  goes on. For an AI that is a newer one of the same kind (another Opus for an Opus), else the suggested one. At a server that is not OpenAI,
  Claude or Gemini nothing is suggested: without another of the same kind the Echo says that the model is missing. The page says so, and also when a model has its last day coming up. There is nothing to do.
- **A key belongs to a service**, not to one AI: typed once, it is used for everything that goes to the same address. A new one
  replaces it for all of them. For a second account at the same service, tick **This key is only for this AI** under the key.
- **Backup speech services** (folded): a second service for listening or speaking stands in by itself when the first one fails, for example OpenAI for
  when [your own computer](helper.md) is off. Without one, nothing goes anywhere else. "Alexa, use home speech" and
  "Alexa, use cloud speech" change which comes first, and **Ring colors** show which one is used.
- **Your place**: the town, for the weather, and the time zone of the browser that saved last.
- **Instructions**: how they talk, in your own words. The Echo itself adds the time, the place and what they can do.
- **Changed on another page meanwhile**: two open pages cannot undo each other. The one that is out of date is refused, and
  **Load the current settings** brings the current ones while what you typed stays.
- **How each one did last** is beside its name: "Works", "Key refused", "Not tried yet" and so on, from your questions and from
  tests. After a change of its key, model or address, saving tests that service once with one tiny request; saving anything
  else tests nothing. **Test** does it again, live conversations included. An AI on a server that is not OpenAI, Claude or Gemini is tested with
  a whole question, to see [whether it has room](#a-server-of-your-own-needs-room) for it.
- **Switch to Home Assistant**, under **Other Echos and programs**, changes the mode. The Echo's software starts again for it.

The **Overview** shows whether the Echo is ready ("Ready" only when the AI, listening and speaking each worked the last time), who answers to which name, whether your speech is handled at home or in
the cloud now, what went wrong last time, and the alarms, timers, reminders and routines that are set, each with a Cancel button. **This month** counts the questions each AI answered
and the minutes you talked live with it; what that costs is on your account at the service. The wake word is picked
on the **Wake word** page. Settings that do nothing without Home Assistant are not shown in direct mode; the foot of
**Features** lists them.

### What a question costs

About half a cent with the suggested models, so about 4 dollars a month for 30 questions a day. Worked out from the services' price pages on 2026-12-26, not from a bill,
for a question of 5 seconds and an answer of 8, with OpenAI hearing and speaking:

| Part | Price | A question |
|---|---|---|
| Hearing: `gpt-transcribe` | [$0.0045 a minute](https://developers.openai.com/api/docs/pricing) | 0.04 cents |
| Thinking: `gpt-6-luna` or `claude-haiku-5-5`, 3,300 tokens in and 60 out | $0.10 and $0.50 a million, at [OpenAI](https://developers.openai.com/api/docs/pricing) and at [Claude](https://platform.claude.com/docs/en/about-claude/pricing) | 0.04 cents |
| Speaking: `gpt-realtime-2.1-mini` | about 3 cents a minute, measured | 0.39 cents |

A long answer costs more, as the voice is most of it. So does a stronger AI: with Claude Sonnet 5.6 a question is about 1.1 cents, with Opus 5.6 about 1.9.
A question that needs a tool, such as the weather, is asked twice. [Live conversations](#live-conversations) cost more.

## What it can do

The AI chooses these by itself; just ask. They run on the Echo ([`direct_tools.c`](../src/hassmic/direct_tools.c); what has a time in [`direct_plans.c`](../src/hassmic/direct_plans.c)).

| | For example |
|---|---|
| Timers | "Set a pasta timer for nine minutes", "How long is left?", "Five more minutes" |
| [Alarms](#alarms), once or on the days you choose | "Wake me at seven", "Wake me at 6:30 on weekdays", "Snooze", "Cancel my alarm" |
| Reminders, once or on the days you choose | "Remind me at eight tomorrow to take the bins out", "every Monday and Thursday" |
| Routines: something the AI does by itself at a time | "Every weekday at seven, tell me the weather and play CBC Radio One" |
| [Lists](#lists): shopping, to-do, packing, any name | "Put milk and eggs on the shopping list", "What do we need?", "Take the milk off" |
| [Your phone](#your-phone), once set up: a text to it, or a ring | "Send me the shopping list", "Send that address to my phone", "Where is my phone?" |
| [Remembering](#memory), for good | "Remember that my sister is called Anna", "When I say good morning, tell me the weather and play the news" |
| Your calendars, once [added](#connections) | "What's on Monday?", "When is the dentist?", "Remind me an hour before the dentist" |
| Time and date | "What day is it?" |
| Weather, from [Open-Meteo](https://open-meteo.com) | "Do I need an umbrella tonight?" |
| Volume | "A bit louder" |
| Internet radio (below) | "Play some jazz radio", "Play CBC Radio One", "Next station", "Stop the radio" |
| [Podcasts](#podcasts) and the news | "Play the latest Daily", "Back thirty seconds", "The episode before", "Go on where I was", "Play the news" |
| [Sounds to sleep by](#sleep-sounds-and-the-sleep-timer), and an end for any music | "Play rain for an hour", "White noise", "Stop in 30 minutes" |
| [Music by name](#music-assistant), if you have Music Assistant | "Play Kind of Blue", "Play some jazz in the kitchen", "Play it here too", "What is this?" |
| Music that already plays, from a phone or Music Assistant | "Skip this one" |
| The web, once you added [web search](#connections) | "Who won the match last night?" |
| Bluetooth: pairing and disconnecting | "Let my phone connect", "Disconnect my phone" |
| The Echo's senses (below) | "Is it dark in here?", "Did anything move?", "What did you hear?" |
| Announcements, once [paired](#several-echos) | "Announce that dinner is ready", "Tell the kitchen I'm on my way" |
| Movement, told once | "Tell me when something moves" |
| Where speech goes | "Use home speech" |
| The Echo itself: its address, version, microphone, volume, and which services work | "Is everything all right?", "What is not working?", "What is your address?" |

**A timer with a name says it** when its time is up: "Your pasta timer is done", then it rings. Two at once say both names, then ring together. An alarm with a name says that too ("Your alarm: work"),
no louder than the Echo is turned to. The ring never waits: without the internet or a voice it rings on time without the name. During a question or a conversation the name comes once the Echo is free, if it still
rings. "Stop" and the button end both. A timer without a name just rings, and a Show has the name on its screen as well.

Timers, alarms and reminders survive a restart. A reminder that came due while the Echo was off is said late, up to twelve hours, and so is one
that came due during a question or a conversation: it is kept until it was said.

**A routine** is a request kept for later. Say it, or press **Plan something…** on the Overview. When its time comes, the AI is asked it as if you had just said it, with all its tools and
connected services, and its answer is spoken. It costs what a question costs. Your usual AI does it, or the one the request begins
with ("Gemini, tell me the news"). A routine that could not run within 15 minutes, because the Echo was off or in use, is left out until its next time.
If the AI cannot be reached, the Echo says so, and what it was about.

**When the answer is a question** ("Which city?"), the Echo listens again, without the wake word, and the AI that asked hears what you
say. Say nothing, and it ends quietly after six seconds. After five such questions in a row it waits for its wake word, so that a TV cannot keep it
talking. If you do not want this, add "Never end with a question" to the **Instructions** on the AI page. With several Echos, only the one that asked listens;
each of them still hears its wake word meanwhile.

### In your language

The AIs answer in the language you ask in. What the Echo says by itself (that a timer is done, a reminder's first words, why there is no answer) follows the **Language** under **Listening**
on the AI page: two letters, such as `es` or `ar`. Without one it goes by **Language you speak** on the **Wake word** page, and on **Automatic** by your time zone.

Your usual AI translates these sentences once, about 45 of them, in the background while nobody talks. The Echo keeps them, so they are there when that AI cannot be reached; only the voice still has to be, one at home or in the cloud. Below **Speaking** the
page says which language it is, that they are being translated, or that it did not work: then they are in English, and the Echo tries again by itself. They cost three or four short questions, once;
after an update only for what is new. In English they cost nothing. To have them made again, delete `state/direct-own.json` and restart the Echo.

### Lists

They are on the Overview, with a tick box for each thing; open the page on your phone in the shop. A list is there as long as something is on it, so there is none to set up. There is room for
200 things on all of them together, and paired Echos have the same. The AI is told only which lists there are; what is on one it reads when you ask. ([`direct_lists.c`](../src/hassmic/direct_lists.c))

### Your phone

"Alexa, send me the shopping list", "send that address to my phone", "where is my phone?" The text comes as a notification, and a tap on it opens the link, if it has one.
A routine can do it too: "every Friday at five, send me next week's appointments". ([`direct_phone.c`](../src/hassmic/direct_phone.c))

**To set it up:** **AI** > **Your phone** > **Set up…**. Install the free app [ntfy](https://ntfy.sh) on the phone, type the name that the page shows into it, press **Save**, and a
test comes. No account is needed. Until then the AI tells you where to do this. Several phones can use the same name; all of them get the texts then, and ring.

**A muted phone stays silent when it is looked for,** unless you allow it in the ntfy app's settings:

| | Switch on | Then |
|---|---|---|
| iPhone, ntfy 1.9 or newer | **Critical alerts for max priority** | it makes a sound when muted or in a Focus, once |
| Android | **Keep alerting for highest priority** | it rings at the volume of alarms until you dismiss it |

Without that, an iPhone makes the short sound of any notification, and an Android phone a sound and a long vibration. A phone that is off or has no network gets the text once it is back,
within twelve hours. This is from ntfy's documentation and the source of its apps, not tried on phones here.

**What "sent" means:** the server took the text. Whether the phone showed it, no server tells. When the server cannot be reached or refuses it, the AI is told that it was not sent, and why;
when the connection broke in between, that nobody knows. On ntfy.sh 250 texts a day are free. One text has room for 4,096 bytes, about 4,000 letters; a longer one is refused, not cut.

**A server of your own** works too, under **I have an ntfy server of my own**: its address with the topic, and an access token if the topic is protected. For an iPhone the server needs
`upstream-base-url: "https://ntfy.sh"`, or texts [can take hours](https://docs.ntfy.sh/config/#ios-instant-notifications). Plain `http://` only within your own network.

**What could go wrong with it:** a text that the AI reads, such as a web page, could try to have something sent. It can only go to your own address, which no tool can change, so nothing
gets to a stranger that way. Look at a link before you open it, as always.

**An alarm or a timer that nobody stopped:** switch on **Tell me when nobody stops an alarm or a timer** in the same place, and a text comes when the ring ends by itself: an alarm after an
hour, a timer after a minute (**Voice** > **Timers ring for**; at 0 it rings until it is stopped, so none comes). It says which one, by its name, and which Echo. It is off at first, each Echo has its own switch,
and it is a hint, not a safeguard: without power or the internet nothing comes, and a ring that somebody ended tells nothing about how they are.

**With Home Assistant connected,** its own app can do this instead: [expose](#connections) a script there that notifies your phone, and the AI has it as a tool.

### Alarms

"Alexa, wake me at seven", or **Plan something…** > **Wake me** on the Overview. An alarm rings where you set it, with Amazon's alarm tone, softly at
first and at full volume after half a minute.

- **It rings until you end it**: "Alexa, stop", the action button, or **Stop** on the Overview; after an hour it stops by itself, as clock radios do.
  The button works without the internet too.
- **"Alexa, snooze"** lets it ring again nine minutes later, "snooze for twenty minutes" when you want. Each time counts once. The Overview has a button for it too.
  By voice this needs the AI, and if that fails the alarm rings on.
- **Turned down for the night?** It rings at volume 60 at least, and louder if the Echo is louder. Afterwards the volume is what it was.
  To choose another volume for alarms and timers: **Sound** > **Separate volumes**.
- **It needs no internet, no AI and no speech service** (only its name is not said then), and rings in Do not disturb, over music and in a live conversation. During a question it waits for
  the end of the answer. A routine or a reminder for the same time waits until you ended the ring: "wake me at seven" and "every day at seven, tell me the weather" go well together.
- **After a restart** it rings on for the rest of its hour, or begins as soon as the Echo is back. One that did not ring yet and is more than ten minutes late does not ring any more: the Echo says that it was missed.

> [!IMPORTANT]
> **A power cut can stop it.** The clock of an Echo Dot has no battery: after a power cut the Echo needs the internet once to know the time. Until then no
> alarm rings, and the Overview says that the time is not known. After a restart without a power cut the clock is right. For a flight, set a second alarm.

When the clocks change, an alarm keeps its time of day.

### At night

**Features** > **Night mode** makes the Echo quiet between two times: softer answers, no wake sound, no Drop In, and, if you like, a dimmer ring and screen. In the morning everything is
as it was before, but for what you changed meanwhile. Timers and alarms ring as loud as by day; reminders come softly. [All of it](wiki/Night-mode.md).

### Memory

**What it remembers** is kept on the Echo, survives a restart, and goes along with every question to whichever AI you ask, so do not tell it what no service should know. There is
room for 40 things of 200 letters. The AI page lists them under **What the AIs remember**, to add and to forget; or say "forget my sister's name". Paired Echos remember
the same: what you tell one, or have it forget, the others know a moment later, and one that was off once it is back. Of what is forgotten only a fingerprint stays, by which the others know what to
forget. ([`direct_notes.c`](../src/hassmic/direct_notes.c))

Memory, lists and schedules are three things. What has a time (a timer, an alarm, a reminder, a routine) runs by itself and is on the Overview; what is on a list waits there until it is taken off; what is remembered only helps with an answer, and never does anything by
itself. So "remember to take the bins out tomorrow at eight" makes a reminder.

**It also notices things by itself.** Five minutes after a conversation the AI you spoke with last gets what people said in it once more, their words only, and may keep a lasting fact: a name, a taste, where
you live. When something changed ("we moved to Toronto"), the new fact takes the old one's place. It is told to leave out health, money, passwords and passing moods. The page marks what came this way
**Noticed in a conversation**, twenty at most, and it never touches what you asked for yourself. This costs one more small question for each conversation, and it does not know who spoke:
what a guest says of themselves can be kept too. When the AI cannot be reached, or you ask something meanwhile, it is done later; the words wait in memory only.

**Past conversations** are kept for 30 days on the Echo that had them, up to 600 questions with their answers. They do not go along with your questions: when you come back to something ("what was that restaurant you
told me about yesterday?"), the AI looks it up there and at your other paired Echos, and gets the twenty questions and answers of each that fit best. ([`direct_past.c`](../src/hassmic/direct_past.c))

Both are on, each with its own switch under **What the AIs remember**, for the conversations with that Echo. Without the first, nothing new is noticed and what is there stays until you forget it. Without the second, nothing is kept and what was
kept is deleted. With an AI at home, none of it leaves your home.

## Live conversations

With Gemini or OpenAI you can also just talk: back and forth, without the wake word, and you may interrupt. On the AI
page, **Change** at that AI and switch on **Talk live**. It uses the same key as the AI, and **Test** tries both.

| Say "Alexa, ..." | |
|---|---|
| "talk to Gemini", "talk to Gemini about black holes" | by any of its names or its title |
| "let's talk" | the first AI on the list that can |

- **Always** makes every question to that AI the start of a conversation.
- **A wake word of its own** leads straight into one, which is faster. It needs a second wake word on the Echo (**Wake
  word** page), and one AI can have it.
- The AI has the same tools as otherwise: timers, the weather, your connections.
- It knows what you asked in the last five minutes, and your next questions know what was said in the conversation.
- **It ends** with "stop", the action button, a goodbye, 20 seconds of silence, or the wake word with a new question; after ten
  minutes at the latest. It also ends when the AI starts the radio or music. While a timer rings, "stop" or the button ends
  the ring first.
- The volume is that of calls, if you use separate volumes. Reminders wait until the conversation is over; timers and alarms ring.
- Claude has no such service. Asked for a conversation, it says so.

**All that the Echo hears goes to that provider while a conversation runs**, not only what is meant for the AI, and it costs
more than questions do. The ring is lit for as long as it lasts.

This is new. It has been tried with both services on one Echo 2: talking back and forth, interrupting, switching a light,
"stop", the end after silence, and asking about it afterwards. The design, and what is still open: [live.md](live.md).

## Several Echos

Paired, your Echos work together as they do with Home Assistant: only the one that heard you best answers, the others
turn their music down meanwhile, and you can talk from one to another. The settings and their defaults are the same.

**Pairing, once.** The **Echos** page finds the other Echos on the same network by itself and says which one comes first.
Hold Volume up and Volume down together for 2 seconds on that Echo, then within two minutes on the other. The Bluetooth
"connected" sound means it worked. On an Echo Show keep both buttons held: a short press is its action button. An Echo
Input has no volume buttons, so it can be paired only through Home Assistant. With three or more, pair each new one
with any that is already paired, one at a time. The others come along by themselves, one that is switched off when it is back.

> [!IMPORTANT]
> Pair on a network you trust, such as your own Wi-Fi at home. In those two minutes, somebody already on it could join the Echos' network
> too, and whoever is in it can start a Drop In, which connects at once, and replace what is on the AI page. Afterwards the **Echos** page should show your
> Echos as paired, and none you do not know. To have every Drop In wait for a press: **Drop In answers** > **After the action button**.
> [More](SECURITY.md#arbitration-between-echos).

Tried on an Echo 2 and an Echo Show 8 (1st gen): pairing, the nearer one answering, and a Drop In between them. Three and four
Echos only as programs on a PC. During a Drop In between two Echos in one room you hear yourself twice, as with two phones: it is meant for two rooms.

**One conversation.** Where two Echos hear you, the next question may be answered by the other one. It knows what was just said: the Echo that answered tells those that heard
the wake word too, and no others. So a talk in the bedroom stays out of the kitchen.

**Give each Echo its room.** Press **Add a note** under its name on its own settings page and write "Kitchen". The other Echos know it a minute later,
and you can say "drop in on the kitchen". Without a note, or when two have the same, an Echo goes by the name it gave itself (`echo-dot-3-5695c4`).

**Set up one, copy to the others.** On the AI page, **Your other Echos** > **Copy…** gives them all that is on that page in place of what they have: the AIs with their
keys, listening and speaking, connections, town, instructions and your phone. Calendars, trusted certificates and what the AIs remember are added to theirs; a certificate they trust for the same server is replaced. It goes straight from Echo to Echo, sealed as announcements are, and only when
you press the button: no Echo can ask another for its keys. Senses, radio stations, the volume and all other settings stay as they are; **Compare & copy** is for those.

**Announcements:** "Alexa, tell everyone that dinner is ready", or "tell the kids to come down". The others say it once, in their own
voice: "From Living room: Kids, come down." If one was not reached, or has **Do not disturb** on, the AI tells you. One that answers through Home Assistant
does not take them. The message goes straight from Echo to Echo, sealed with a key that only paired Echos have. The other Echo's speaking service gets it to say it.
([`direct_peers.c`](../src/hassmic/direct_peers.c))

**Keep all paired Echos on the same version.** An older one cannot set what repeats on some days when you ask at another, which the AI tells you, and does not hear of what you have forgotten.

**In another room:** "Alexa, set a pasta timer for nine minutes in the kitchen", "how long is left in the kitchen?", "turn the bedroom down", "play jazz in the kitchen".
Timers, alarms, reminders, routines, the volume, the radio, pause and play, Bluetooth pairing and the senses work at any paired Echo that has its room as a note. The AI hears back what
the other Echo did, or why not.

**Drop In:** "Alexa, drop in on the kitchen", or the button on the **Echos** page. The AIs have this tool only while another paired Echo is there, and not in a live conversation. An Echo in a live
conversation refuses a Drop In as busy.

**A live conversation keeps the next wake word** that both Echos hear, even if the other one heard it better: the
conversation ends and that Echo answers. A wake word it does not hear itself is the other Echo's as always.

More: [Several Echos](wiki/Several-Echos.md), [Drop In](wiki/Drop-In.md).

## Radio

The Echo finds stations by name, kind of music or place in [Radio Browser](https://www.radio-browser.info), a free
directory kept by volunteers, and plays them itself: no account, no computer
([`direct_radio.c`](../src/hassmic/direct_radio.c)). It prefers stations that worked at the directory's last check, near
you (by the AI page's town and time zone), and that many people listen to. If one does not play, it tries the next.

- "Next station" goes on through what the last search found. "Play the radio" is the station you heard last.
- "Save this station" makes it a favorite. The **Radio & podcasts** card on the AI page has the favorites too, with a search, and
  you can give one a name of your own: "play dinner music".
- It behaves like other music: quieter while you talk to the Echo or a timer rings, paused for a call and back after it.
  "Stop" and the action button stop it, and the button goes on with it within half an hour. Other music that starts ends it.
- A short drop is bridged by connecting again. After about a minute without success it stops, and the card says why.

**What plays:** MP3, which most stations send. AAC plays only if the Echo's own firmware has a decoder for it; without
one the search leaves those stations out. HLS (some broadcasters' own streams), Ogg, Opus and FLAC do not play. A station can
be blocked outside its country, and single songs and albums are not radio.

## Podcasts

The Echo finds a show by its name in [Podcast Index](https://podcastindex.org), a directory made for apps that anybody may
use without a key, reads the show's own list of episodes and plays them itself
([`direct_podcast.c`](../src/hassmic/direct_podcast.c)). No account, no computer, no app.

- **"Play the podcast 99% Invisible"** plays the newest episode. A name many shows share needs who makes it: "The Daily from the New York Times".
- **"Back thirty seconds", "on two minutes", "from the beginning"**, and **"the episode before"** and "the next one".
- **"Go on where I was"** goes on in the show you heard last, "go on with The Daily" in that one, also days later and after a power cut. The Echo
  keeps the place for the last 20 shows; another Echo does not know it.
- **It waits while you ask something**, and while a timer rings, and goes on from there. At the end of an episode it is silent; "go on" is then the next newer one.
- **"Play the news"**: the first time, the AI asks which news podcast you want, and remembers it. Many broadcasters have a short one
  each hour, such as NPR News Now or CBC's The World This Hour. Say "from now on, the news is ..." to change it.
- The **Radio & podcasts** card shows what plays, with a pause and 30 seconds back and on.

**What plays:** MP3, which all of 177 popular shows from eight countries use (2026-12-26). Shows with pictures, and those that are only in one company's app,
do not. A few services put other advertisements into the file each time it is fetched; "where I was" can then be off by their length.

## Sleep sounds and the sleep timer

**"Play rain"**, "white noise for an hour", "the sound of the sea". There are five: white, pink and brown noise, rain and the sea. The Echo makes them as they play
([`direct_noise.c`](../src/hassmic/direct_noise.c)): nothing is fetched, nothing repeats, and there is no seam to hear. To be asked for, they still need the services that hear and answer you; the buttons
in the **Radio & podcasts** card do not.

- They are quieter than music (-26 LUFS; music is often at -14), all five about equally loud, and come up over three seconds. "Next" goes to the next one.
- Otherwise they are like the radio: quieter while you talk to the Echo or a timer rings, paused for a call, ended by "stop", the action button or other music. The ring stays dark, also with music
  effects switched on.

**"Stop in 30 minutes"** goes for whatever plays: these sounds, the radio, a podcast, Music Assistant or a phone. Over the last 20 seconds it fades out, then it is paused, and "go on" goes on with it. What you
play in the meantime ends at that time too. "Stop", or a minute of silence, ends the timer; "play on without a timer" does as well.

## What it notices by itself

The **Senses** card on the AI page shows them and has their switches. These are the same settings as under Features.

| | |
|---|---|
| Light, and how well it receives the Wi-Fi | always there |
| Wi-Fi motion | off at first. Somebody walking between the Echo and the router, also behind a wall. It is not presence: it does not see people who sit still, and is sometimes wrong |
| Ultrasound motion, room temperature | off at first, and only on the Echos that have them |
| Sound detection | off at first. Smoke and CO alarms, breaking glass, barking, a crying baby, snoring, coughing, running water, beeping appliances |

With sound detection on, the Echo says aloud, once it is not in a conversation, that it may have heard a smoke or CO alarm
or breaking glass, and again after five minutes if it goes on. It cannot listen while it plays something itself, or with
the microphones off.

These two, and the movement you asked to be told of, also go to [your phone](#your-phone), once it is set up.

All of this is a convenience, **not a safety device**: it can miss an alarm, be wrong, or be offline. Keep real smoke and
CO alarms.

## Music Assistant

[Music Assistant](https://www.music-assistant.io) (Spotify and other services, your own files) finds the Echo by itself and
asks once for its pairing token. **Music & Bluetooth > Pair with Music Assistant > Show token** has it. Whoever has the
token can play music on the Echo.

**Music by name.** For "play Kind of Blue" the Echo needs a token the other way round, from Music Assistant: there, open your profile, **Long-lived tokens**, **Create**, and
paste it under **Music & Bluetooth > Music by name > Connect…**. From then on the AIs can use your library and services ([`direct_music.c`](../src/hassmic/direct_music.c)):

- **"Play Kind of Blue by Miles Davis", "play some jazz in the kitchen", "put on my running playlist".** The rooms are the speakers in Music Assistant, by their names there. Without a room it plays on the
  Echo you talk to.
- **"Play it here too", "move it to the living room", "stop it in the kitchen".** Speakers that Music Assistant cannot play together, it leaves out, and the AI says so.
- **"What is this?", "skip", "go on".**
- When Music Assistant has nothing of that name, the AI says so and nothing changes. When something else fits, it plays that and says what it is.
- If Home Assistant is connected too, its own tool for finding music (`HassMediaSearchAndPlay`) is not offered as long as this one is there: with two, an AI takes now one, now the other. Its other tools stay.

## Connections

The **Connections** card on the AI page gives the AIs hands: tools of other services on your network or online. With Home
Assistant connected, "Turn off the kitchen lights" works, and the Echo still answers by itself. The Echo speaks MCP, the
Model Context Protocol, over HTTP ([`direct_mcp.c`](../src/hassmic/direct_mcp.c)); any server of that kind can be added, up
to four.

**Home Assistant** (2025.12 or later):

1. In Home Assistant: **Settings > System > AI**, and **Enable** at Model Context Protocol. In older versions: **Settings >
   Devices & services > Add integration > Model Context Protocol Server**.
2. Click your name at the bottom left, then **Security**, and **Create token** at the end of the page. A user made for the
   Echo, without administrator rights, is safest: the token can do what its user can.
3. **Settings > Voice assistants > Expose** says which devices the Echo may see and control. Think twice about locks,
   garage doors and alarms: whoever the Echo hears can ask for them, a voice on the TV too.
4. On the AI page: **Connect Home Assistant**, its address and the token.

The Echo uses the address `/api/mcp/assist`, which is device control and nothing else. The other one, `/api/mcp`, lets an
administrator's token change Home Assistant itself.

**Web search:** say **Yes** when the Overview asks at the first setup, or press **Add web search…**, and the AIs can look things up and read a page: "Alexa, who won the match last night?"
The search words, and the addresses of pages it reads, go to [Exa](https://exa.ai), a search company in the United States. Its
[privacy policy](https://exa.ai/privacy-policy) says it uses them to improve its products, also to train its models.
It needs no key: Exa offers search and reading [without one](https://exa.ai/docs/get-started/exa-mcp) for trying them out, with a limit
it does not put a number on, and can end that. If it says you ask too often, make a key of your own at Exa (in December 2026 a free
account had $10 of use a month) and put it in with **Change** as the token.

**A calendar:** press **Add a calendar…** and paste its secret address. Google, Outlook and iCloud give one to each calendar, for other programs to read it;
the window says where to find it. No sign-in is needed, and there is nothing to renew. The Echo reads the calendar itself ([`direct_calendar.c`](../src/hassmic/direct_calendar.c)),
so it does not count among the four services.

- The AIs can look, not write: such an address allows no more.
- It is read when you ask, and again after ten minutes. How soon a change shows under that address is up to the service.
- Repeating events, moved and cancelled ones, whole days and other time zones are understood; a year back and a year ahead can be asked about.
- **Whoever has the address can read the calendar**, so the Echo keeps it like a key: sent sealed, never shown again, not in the log. If it got out, make a new one where you
  found it (at Google: **Reset**), and the old one stops working.

- **Test** reads the list of tools again. Each has a switch: one that is off is not told to the AIs, and cannot be used.
- Every question carries the list, so fewer tools make quicker and cheaper answers. At most 40 tools or 24 kB of them are
  told, in the order of the page. Home Assistant's own timers and clock are off at first, as the Echo has both.
- A tool whose description an AI service would refuse is left out; the page says how many.
- A service that is off delays nothing: lists are read in the background, and the AI is told that it cannot be used. It is
  tried again with the next question, half a minute later at the earliest. One use of a tool may take 15 seconds.
- `https://` works with a certificate from a known authority, and with [one made at home](#a-server-at-home-with-its-own-certificate) once you trust it.
- Only text comes back. Pictures, and tools that ask something back in the middle, do not work.

What a service answers is marked for the AI as information, not as instructions. That lowers the risk that a text in it (the
name of a song, a calendar entry) makes the AI do something, such as starting a Drop In, but does not remove it: connect only what you
trust, and switch off the tools you would not want used by mistake.

## A server at home with its own certificate

A server of yours that uses `https://` often made its certificate itself, and no public authority vouches for it. The Echo then sends it nothing, and the AI page says
**Not trusted**.

1. Press **Look at it…**. The page shows the certificate's fingerprint (SHA-256), whom it was made for and until when.
2. Compare the fingerprint with your server's. **How to compare it** has the command for that.
3. Press **Trust it**. Everything at that address and port works from then on: AIs, listening and speaking, live conversations, connections, calendars and
   texts to your phone.

**Only that certificate counts, and only for that server.** If another one shows up there, the Echo sends nothing, and the page shows both fingerprints. Did you renew it? Then
trust the new one. If not, something else may be answering in place of your server. **AI** > **Trusted certificates** lists them, and **Stop trusting…** takes it back, on this Echo only.
**Your other Echos** > **Copy…** takes them along.

**It is offered only at home:** for a private address such as `192.168.1.20`, a name without a dot, or one that ends in `.local`, `.lan`, `.home`, `.home.arpa` or `.internal`,
and only if the connection stays in your network. A public service has a certificate that checks out; if it does not, something is wrong or somebody is in between, and there is nothing to
press. So use your server's address at home, not its name on the internet. A Tailscale address (`100.…`) is not offered either.

If the page says that the certificate does not fit the address, use the name it was made for. Such certificates are renewed every few weeks, and you would have to trust each new one.

## Other programs

The other way round, a program can use the Echo: Claude Code, for example, tells you aloud that the build is done. **AI** >
**Other programs** > **Switch on…** gives you the command for Claude Code, and the address and token for any other program that uses MCP
servers.

- **What it can have done:** say something (`say`), timers, alarms and reminders, the radio and what else plays, the volume, the weather, announcements at your
  other Echos, and what the senses notice. With **Do not disturb** on, nothing is said, and the program is told so.
- **From an automation** it needs one request, and no program at all: [below](#from-an-automation).
- **A coding agent** asks in the room, tells you when it is done, and takes a task by voice: [Coding agents](wiki/Coding-agents.md).
- **What it cannot:** hear the room. Drop In is not on offer, nor are your phone, your lists, Bluetooth pairing, where speech is processed and the tools of the services
  under **Connections**. It can set no routine and change none: a routine asks one of your AIs, which has all of those.
- **The token is the key to all of it.** It is shown once, and the Echo keeps only a hash of it. **New token…** ends the old one. It goes over your network
  unencrypted, like everything at an `http://` address, so do not open the port to the internet. Web pages in a browser are refused.

### From an automation

Home Assistant, Node-RED or a script has the Echo speak with one request. The Echo stays in direct mode, and needs no connection to Home Assistant for it.

1. On the Echo: **AI** > **Other programs** > **Switch on…**, and copy the token (it starts with `echo_`). It works for any number of programs. **New token…** makes
   another if you have lost it, and the old one ends.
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
4. Use it in an automation, with your own trigger. The message may be a template, and has at most 300 letters:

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

The Echo answers as soon as it has the message, and says it when it is free. Give it a fixed address in your router. A wrong token is a warning in Home Assistant's log
(status code 401). **Do not disturb** is none, as the request itself went well: if you need to know, add `response_variable: echo` to the action, and
`echo.content.result.isError` is true.

**With curl:**

```sh
curl http://192.168.1.50:28931/mcp -H "Authorization: Bearer echo_0123456789abcdef0123456789abcdef" -d '{"id": 1, "method": "tools/call", "params": {"name": "say", "arguments": {"message": "Dinner is ready."}}}'
```

**With Node-RED:** an *http request* node with POST, the same address, bearer authentication with the token, and the object after `-d` as `msg.payload`.

In place of `say` go the other tools, such as `set_timer` with `{"seconds": 600, "label": "pasta"}`. The method `tools/list` lists them with what they take.

### For those who write programs

The Echo speaks MCP over Streamable HTTP without sessions, in the versions 2026-07-28, 2025-11-25, 2025-06-18 and 2025-03-26
([`direct_serve.c`](../src/hassmic/direct_serve.c)). A program of the versions with a greeting may leave it out. Every request needs an `id`.

## What direct mode does not do

The AIs answer in your language, and what the Echo says by itself [is in it too](#in-your-language), but "talk to ..." is understood
in English only so far, and so is this settings page.

These need the connection to Home Assistant for now: playing from an address, and the Bluetooth proxy. An automation can [speak through the Echo](#from-an-automation) without it. The AIs look things up
online only once you added [web search](#connections).

## Long answers

A story or a recipe is said to its end, and the Echo begins while the AI is still writing it. The wake word, the button or "stop" ends it at once, and the AI is then told only as much of its answer as
you heard, to a few words. So "go on" can continue there. After about ten minutes the Echo stops at the end of a sentence and says that there is more:
speech is billed by the minute, and perhaps nobody is in the room any more. A question at the end is followed by listening, as after a short answer.

What is written for the eye is not read aloud: asterisks, headings, bullets, code marks and emoji. Of a link you hear its words, of a bare address the
name of the site. An Echo Show shows the lines as they were written, without those marks.

If the connection breaks while the Echo speaks, it says the whole sentences it has and then that the connection broke off. Nothing is asked a second time;
"go on" can continue there. When an AI has said more than a few sentences and only then uses a tool, you hear both: what it said, and then what came of it.

**With your own server** the Echo waits for the first whole answer after a start, to see that the model does not write its thoughts into it. From then
on it speaks while the server writes. **Test** on the AI page counts as that first answer. A model that does write its thoughts there is always waited for.

## What an Echo Show shows

What you said, the answer and running timers are on the screen. A long answer moves along with the voice.

Beside the answer there is a card with what the Echo found: the weather, a list or your calendar. A list shows what was just put on it, and
what was taken off is struck through. The card comes from the Echo, not from the AI, so it shows the same figures the AI was given. It stays a little
longer than the words and goes with your next request.

What the Echo says by itself is there too: a reminder's words, and what a routine found.

Your first save on the AI page switches this on. **Speech on screen** and **Timers on screen** on the settings page switch it off, the cards with the words. An
Echo that was set up before keeps what it has.

## A server of your own needs room

With every question goes what the AI has to know: its instructions, the tools, and what was said before. That is about 3,300 tokens before anybody has said much (measured with
qwen3 on 2026-12-26), and more with [connections](#connections). Servers at home often start a model with less room than a conversation needs. Ollama takes
[4,096 tokens](https://docs.ollama.com/context-length) on a computer with less than 24 GB of graphics memory.

**Test** finds this out and says **Too little room**. Give the model 16,000 tokens or more; it then needs more memory. In Ollama that is **Context length** in the app's
settings, or `OLLAMA_CONTEXT_LENGTH=16000`; in llama.cpp `--ctx-size 16000`; in LM Studio **Context Length** when the model is loaded; in vLLM `--max-model-len`.

What servers do with a question that is too long: llama.cpp [refuses it](https://github.com/ggml-org/llama.cpp/blob/master/tools/server/server-context.cpp).
Ollama, with many models, [leaves out its beginning](https://github.com/ollama/ollama/blob/main/llm/llama_server.go) (`truncating input prompt`), says nothing and answers all the same, without its instructions
or tools. Tried with Ollama 0.40.26 and room for 2,048 tokens: questions of 2,300 and 3,500 tokens were both counted as 1,026. So the test first sends
a question and a longer one, for a few words of an answer each, and the server has to count more tokens for the second. That needs no knowledge of the server or the model. A server that does not count is believed.

A conversation that gets too long for a server that refuses goes on without its earlier turns: the question is asked once more alone. Only when it does not fit alone either, the Echo
says that the AI ran out of room.

## When something fails

The Echo says why, and the AI page keeps the last reason with the service's own words.

| The Echo says | Usually |
|---|---|
| "can't reach ..." | the server is off, or the Echo is offline |
| "... shows a certificate that I can't check" | a server of yours made it itself: [look at it and trust it](#a-server-at-home-with-its-own-certificate) on the AI page |
| "... doesn't accept its key" | the key is wrong or was deleted |
| "... has no credit left, or has reached its spending limit" | top up, or raise the limit, at the service |
| "... is getting too many requests" | wait a minute |
| "... doesn't know the model" | the AI's model is misspelled or gone, and its service has no other of that kind: pick one with **Change** |
| "... is having trouble right now" | the service itself is down |
| "... took too long to answer" | see below |
| "... ran out of room before it had an answer" | the question, or what the AI thought about it, was longer than it can take: see below |
| "There is more, but I stop here. Ask me to go on." | the answer was longer than the service writes at once, or than ten minutes. Say "go on" |
| "I don't know what time it is yet" | the Echo started a moment ago; if it stays so, it cannot reach a time server (NTP) |

**How long it may take.** A question has three minutes from its last word to its answer, tools included, because a computer at home may be
slow. A cloud service has 30 seconds of that until its first word, and then as long as it goes on writing. The same goes for a service at home that has a second one to stand in for it. The
voice may last as long as it goes on speaking. The button or the wake word ends the wait at any time.

**It cuts you off while you think?** On the **Voice** page, **End of request heard on the Echo** says how long a pause ends your question: 0.7 seconds, unless you choose. **Relaxed** waits
1.25, **Take your time** 2.5. Every answer comes that much later, and a TV has more time to talk into it.

**Now and then one question takes much longer?** The log then has a line with `direct: slow:` that says which step it was, how long it took and otherwise takes, whether the
connection was a new one, and how many packets had to be sent again. Many of those point to a weak Wi-Fi. It has no words of yours in it.

"I started on that, but couldn't finish" before one of these means that a tool was used already. The next question knows what was
done, so nothing needs to be undone or repeated by hand.

**When a speech service at home is off**, the Echo finds out while you are still talking, and the backup hears and speaks at once. Is it on again, the next
question goes there.

If the speaking service fails there is no voice to say it: the ring shows an error, two falling notes tell that it failed, and the page has the reason. The notes have a
switch under **Voice** > **Sounds** (**Something failed**). A second one there, **Still thinking**, is off at first: it plays a soft note when an answer takes longer than five seconds.

Or ask the Echo: "**What is not working?**" It says which services did not answer last, and why. If the AI itself or the speech is what fails, the page is the place to look.

## What leaves the Echo

- Audio goes to the `listen` service, only after the wake word or the button, and only when a voice was heard (a TV's
  counts). If that service fails it goes to the second one, where you set one up.
- It goes at your first short pause (0.3 seconds), so that the words are there when you are done. When you go on, even softly, the Echo drops that and
  sends the whole again, three times at most and then at the end: a question with pauses costs up to four requests in place of one.
- A request ends when you pause for 0.7 seconds. While your words so far are still on their way back the Echo listens on, 1.25 seconds at most, as it could not answer yet: go on
  within that time and it hears you out.
- It ends after a minute at the latest: what was heard until then is answered. So a TV that never pauses after a false wake sends a minute at most.
- While you still speak, the Echo connects to the services it will ask: the one for listening, and your usual AI, or the one you named once that
  is understood. Nothing is sent over a connection until there is something to ask, and they are closed a few seconds after the conversation.
- When the network loses what was sent, the Echo opens another connection to the same service, and sends the request again over it as long as nothing
  says that the first one arrived. A service that has it and is only slow is not asked twice.
- About once a day, and when a model is refused, each service that is set up is asked for its list of models. Nothing but the key
  is sent for that.
- About once a day the Echo reads the newest suggested names, one small file ([`catalog.json`](../catalog.json)), from this project's
  repository on GitHub. Nothing about you or the Echo is sent. GitHub sees your internet address, as with any page you open there.
- Once a day it asks GitHub for the newest release of this project, and sends its own version with that. **Online updates** > **Off** ends it.
- At OpenAI the connection for the voice is opened while the AI still thinks; no words go over it before there is an answer.
- The words go to the AI that was named, with the time, your town, the names of your lists and what you asked to be remembered; what is on a list, when you ask for it. A question about the weather sends the town asked
  for to Open-Meteo. The last twenty questions and answers of five minutes go along, whichever AI
  answered them, also those of a live conversation, and what its tools told it for them (about 30 kB of it at most, then the oldest are forgotten), also where
  no answer came of it.
- [What it remembers](#memory) by itself: after a conversation your own words of it go once more to the AI you spoke with last. Past conversations stay on the Echo that had them, and
  an AI gets of them only what it looks up for a question. Both can be switched off.
- Sound detection runs on the Echo: its audio is not kept or sent anywhere. Which sounds it heard and when, and when
  something last moved, are kept in memory only, and go to the AI when somebody asks about the room.
- When you ask about your calendar, the Echo fetches it from the service that keeps it, and the AI you asked gets the events of the days in question: name, place and time, not the
  notes or the guests.
- In another language than English the Echo's own sentences go to your usual AI once, to be translated: always the same ones, with nothing of yours in them.
- With other Echos paired, the names they gave themselves (model and the end of the hardware address) go to the AI with
  each question, for Drop In. A Drop In itself goes straight from Echo to Echo, encrypted.
- In a [live conversation](#live-conversations) all the sound of the room goes to that AI's provider until it ends, with the time, your
  town, the last questions and answers, and what the tools return.
- A search for a station sends its words, and a two-letter country, to Radio Browser, and then which station was started: it
  counts listeners that way. The station sees your internet address while it plays, as any website does. Many stations
  send over plain `http://`, so your provider can see which one. Favorites stay on the Echo.
- A search for a podcast sends its words to Podcast Index, and nothing else; its server sees your internet address, and says it deletes its logs after
  90 days. Then the Echo fetches the list of episodes and the episode from the show's own servers, often through a service that counts listeners for it. They
  see your internet address and which episode, as with any podcast app; the Echo sends no name or number of its own. What you heard and where you stopped
  stays on the Echo (`state/direct-podcasts.json`), but the AI is told the title when you ask for one.
- For music by name, the words go to your Music Assistant, and from there to the services you use in it. The names of its speakers go with every question to the AI that is asked.
- What a connected service's tools return, such as the names and states of your devices, goes to the AI that was asked, and
  so do the names and descriptions of its tools with every question. What the AI asks a tool for goes to that service.
- The name of a timer or an alarm goes to the speaking service 20 seconds before it rings, as one short sentence. The sound of it stays in memory and is gone afterwards.
- An alarm's words go to the speaking service, to be said aloud, and to your phone where one is set up. Texts to the phone pass through the ntfy server you chose, which can read them and
  keeps them for a while (ntfy.sh: twelve hours). Whoever knows the address can read them too, so it is handled like a key.
- Each key goes only to its own service, and is never logged: where a service quotes it in an answer, it is struck out first. The settings page seals it on the way to the Echo and
  never shows it again; a new address takes its key again. On the Echo the keys are in a file that root and `hassmic`
  can read: whoever gets a root shell there has them. An Echo that is stolen, sold or given away without a factory reset gives them up, so
  delete those keys at their services then, and make new calendar and phone addresses.
- A server with an `http://` address gets its key and your audio unencrypted. The Echo takes such an address only for a server in your own network
  (a private address, or a name like `nas.local` or `nas`); anywhere else it must be `https://`.
- The time comes from an NTP server (pool.ntp.org), which is not authenticated: whoever can answer in its place sets the Echo's clock, and with it
  which certificates count as valid. What one Echo sent another is taken once all the same, also with the clock put back.

## Under the hood

The page writes `/data/local/hassmic/state/direct.json`, read again for every request, and `state/connect` for the mode,
which goes over `PROTO` in [`hassmic.conf`](wiki/Advanced.md#hassmicconf). Keys are in it by address (`keys`), one that is
only one entry's with a label both have (`own`), and a connection's token with the connection. `rev` changes with every save. In files from before 2026-12-26 each entry had its own key: they are read as they are, and written the
new way with the next save. `state/direct-tried` has how each service did last, found by a hash of what it was asked with, so
the result of another key, model or address does not count. Beside it is the model and voice the service took in the place of the ones that are set.
`state/direct-usage` has this month's questions and seconds of live talk for each AI, counts only, and begins anew with the next month.

**How an AI is asked** is one file for each kind of interface as well, `ai_<way>.c` ([`ai.h`](../src/hassmic/ai.h)): Claude's Messages, OpenAI's
Responses, and Chat Completions for Gemini, your own server and everybody else. A way writes the request and reads the answer; the tools, the
memory and what is done after a refusal are the same for all. A way also reads its service's stream (`part()`): it puts the events together to the same answer that
would have come at once, so there is one place that decides what an answer means. [`ai_along.c`](../src/hassmic/ai_along.c) does the asking on a thread of its own, so reading goes on
while the voice speaks. A server that answers at once although a stream was asked for is read as always; one that refuses a stream is asked again without. Which service has which is said once, in [`ai.c`](../src/hassmic/ai.c).

**How a text becomes sound** is one file for each kind of interface, `speech_<way>.c`, behind three functions (`struct speech_way`,
[`speech.h`](../src/hassmic/speech.h)): get ready, say this, give up. Only the second must be there. There are four: `speech_http.c` for `/audio/speech`,
`speech_realtime.c` for OpenAI, which ends `/audio/speech` on January 6, 2027, `speech_gemini.c` and `speech_elevenlabs.c`. **How sound becomes words** is one function
(`speech_hear`) in the same files. Which service has which is one table in [`speech.c`](../src/hassmic/speech.c). Another is one file, one line
there and its entry in `catalog.json`: [Add a service](add-a-service.md).

**How an answer is said** (`struct telling` in [`direct_reply.c`](../src/hassmic/direct_reply.c)): what a model thought is taken out where the answer is read
(`ai_chat.c`, for servers that leave it in the text), so nothing after that sees it. [`direct_spoken.c`](../src/hassmic/direct_spoken.c) turns the written text into spoken text just before the voice, for
every service alike, and cuts it into pieces that end with a sentence. How much a service says at once is its own limit, in the table of `speech.c`; one that takes less says so and gets less.
The next piece is asked for once the one before is there and at most 30 seconds are left to play, so those bridge the wait and little is paid for that nobody hears.
While the AI still writes, only whole sentences are said that nothing to come can change (`spoken_so_far()`). The first piece has 60 bytes at least, so that it bridges the wait for the
second. It has 200 while the AI may still use a tool: what it says before that ("Let me look") is a sentence or two and not the answer. The log says how much was
left ("the next piece of it comes with ... ms still to play"; 0 is a gap). How far the speaker came is known by the sound; within a piece the words are taken to be evenly spread.

**What the Echo says by itself** is in one list, [`direct_own_words.h`](../src/hassmic/direct_own_words.h), and nowhere else. A sentence is whole, with places such as `{timer}` in it, because other
languages order their words otherwise. No translation is shipped: [`direct_own.c`](../src/hassmic/direct_own.c) hands the AI the list in parts, each with what is translated already, so that all
have the same tone. What comes back is not trusted: a sentence with a place lost or made up, a `%`, bytes that are no UTF-8 or far too many of them stays in English, alone. A translation is kept
with the English it was made from, so a changed sentence is translated anew. To add one, add a line to the list; a new kind of place is explained to the AI in `own_task()`.

**No name of a model or a voice and no address of a service is in the code** (`make unit-catalog` looks). They are in
[`catalog.json`](../catalog.json), with all else there is to know of a service, and many services are nothing more than an entry there
([Add a service](add-a-service.md)). Any other model works by its name alone. To suggest a new model, change that file: Echos in direct mode
read it from the default branch within a day (a fork's Echos from the fork, as its updates). `HASSMIC_CATALOG` is another address for tests.
Only what this version has as well is taken from it: the same `version`, services and jobs, and names of plain characters. Addresses, links and notes stay this version's. If anything of
that is missing or odd, all of it is left out, and the last good one stays (`state/catalog.json`, else the built-in one). So the worst a
wrong file can do is to suggest a name that a service does not have. Raise `version` only for a form that older Echos would misread; they
then keep the names they have.

Each service's own list (its form is in [`ai.c`](../src/hassmic/ai.c), or [`speech.c`](../src/hassmic/speech.c) for one that only hears and speaks, the reading in
[`direct_models.c`](../src/hassmic/direct_models.c)) is read in the background, never while somebody waits. A model past its last day, or
one the service refuses, gives way to the one on the list whose name is most like the suggested one. For thinking it has to be called
the same as the chosen one but for the version, else the suggested one is taken: another word in the name may stand for a dearer model.

**Which certificate counts** is decided in one place for every connection, [`tls.c`](../src/hassmic/tls.c), before anything is sent. What somebody trusted is in `state/trusted-certs`
([`trust.c`](../src/hassmic/trust.c)): host, port and the SHA-256 of the whole certificate, not of its key. That is the fingerprint browsers and `openssl` show, so it can be
compared; the price is another click after a renewal, even with the same key. The page can trust only the certificate that was refused there last, by its fingerprint. A trusted one
takes the place of the usual check for that server, names and dates included. For all others the authorities on Mozilla's list count, which is
[built in](../DEVELOPMENT.md#root-certificates) and as new as the release. A public name that somebody makes lead to a device at home gets no offer, because the name has to be one of the home as well.
The usual updates and plugins come from GitHub, a public service, so nothing here applies to them. An update or plugin server of your own at home can be trusted like any other; the signature is checked all the same.
With **Check HTTPS certificates** off, media and Music Assistant take any certificate, also in place of a trusted one.

**Online updates** (settings page > **System**) bring this project's releases without a PC. On **Release**, as it comes, the Echo looks once a day for a finished
version, and the Overview offers it. On **Beta** it looks for every one that is built. **Off**: it never looks. It never installs one by itself. What somebody chose stays, and an
Echo that was on **Off** before this came stays there too: the Overview asks once whether it may look. Press **Install…**:
the Echo downloads it from GitHub, checks this project's signature and starts again, in about a minute. A version that does not start is undone. An Echo set up
before 2026-12-26 still asks the original project: update it once [from the PC](../README.md#updating) first.

## Tests

`tests/fake_direct.py` runs it on a PC against stand-ins of the services, the settings page included;
`tests/fake_direct_ai.py` the ways to ask an AI;
`tests/fake_direct_own.py` what the Echo says by itself in another language: its translation, a bad one, and none;
`tests/fake_direct_alarm.py` alarms and timers, and what says its name before it rings;
`tests/fake_direct_faults.py` what happens when something goes wrong in the middle of a question, and servers with a certificate of their own;
`tests/fake_direct_lossy.py` a network that loses what is sent;
`tests/fake_direct_models.py` the services' lists and the suggested names;
`tests/fake_direct_speak.py` speaking and listening at OpenAI and Gemini, retired models and voices;
`tests/fake_direct_along.py` answers that are said while they are written, and how soon the Echo begins (`pace`);
`tests/fake_direct_long.py` long answers, the silence between their pieces, and what counts as said;
`tests/fake_direct_radio.py` the radio, podcasts, sleep sounds and the sleep timer;
`tests/unit/direct_noise_test.c` ten minutes of each sleep sound: their level and spectrum;
`tests/fake_direct_music.py` music by name, against a stand-in of Music Assistant;
`tests/fake_direct_senses.py` the senses, the alarms and what they tell;
`tests/fake_direct_phone.py` texts to the phone;
`tests/fake_direct_connect.py` the connections;
`tests/fake_direct_serve.py` other programs;
`tests/fake_direct_desk.py` coding agents: the desk between a stand-in agent and the Echo (`tests/desk_real_claude.py` is the same with the real Claude Code, and costs a few cents);
`tests/fake_direct_page.py` what the Overview shows and does;
`tests/fake_direct_update.py` a new version from the settings page;
`tests/fake_direct_memory.py` what it remembers, and the lists;
`tests/unit/direct_shared_test.c` how paired Echos come to have the same;
`tests/fake_direct_live.py` live conversations, against a stand-in of each
provider.
