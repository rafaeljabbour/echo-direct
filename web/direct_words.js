// The settings page's words in direct mode (state.direct, from the Echo): what is written for Home Assistant says here what
// it does without it, and what does nothing without it is off its page and named once, on Features.  app.js build() calls
// directWords() before it draws; in Home Assistant mode everything is as app.js has it.

// Settings that only Home Assistant makes use of (main.c: struct proto's calls that proto_direct.c has not got).  The value: whether it is of use all the same
const DIRECT_NEEDS_HA = {
  wake_events: null, request_text: null, whisper_detection: null, audio_jack: null, bluetooth_proxy: null, ring_rotation: null,
  bluetooth_announcements: null, bluetooth_announcement_language: null,      // Home Assistant's voice says them
  bluetooth_speaker: () => !!settingValue('bluetooth_speaker'),             // finding one takes Home Assistant's switch; one paired before plays on
  bluetooth_speaker_delay: () => !!settingValue('bluetooth_speaker'), bluetooth_speaker_keep_awake: () => !!settingValue('bluetooth_speaker'),
  bluetooth_speaker_stay_connected: () => !!settingValue('bluetooth_speaker'),
};
// No use for a switch: direct mode always asks for the time and sends the wake word along, and reads the other two whenever it is asked (Senses, AI page)
const DIRECT_ALWAYS = ['internet_time', 'wake_word_in_request', 'light_sensor', 'wifi_signal'];
const directHides = (name) => !!(state && state.direct) && (DIRECT_ALWAYS.includes(name)
  || (name in DIRECT_NEEDS_HA && !(DIRECT_NEEDS_HA[name] && DIRECT_NEEDS_HA[name]())));

const DIRECT_PAGES = {
  overview: { intro: 'Is it ready, who answers, and what is running.' },
  ai: { intro: 'Which AIs the Echo asks, how it hears and speaks, and what it knows about your home. Say a name after the wake word to pick an AI.' },
  wake: { intro: 'The word that wakes the Echo, and what listens for it. Until it hears that word, nothing leaves the Echo.' },
  voice: { intro: 'How the Echo hears you, and the sounds it makes. The voice that answers is on the AI page, under Speaking.' },
  sound: { intro: 'How loud the Echo is, and how it sounds. Quieter at night: Night mode, on the Features page.' },
  media: { intro: 'Play music from your phone over Bluetooth, or from Music Assistant if you have it. To pair a phone, say “Alexa, let my phone connect”.' },
  features: { intro: 'Optional extras. The AIs can use what is on here: ask “Is it dark in here?” or “Did anything move?”.' },
  radio: { intro: 'For smart home experts: the Echo\'s Thread and Zigbee radio, for Home Assistant or Zigbee2MQTT on a computer of yours. Talking to the Echo does not need it.', nav: 'This Echo' },
  plugins: { intro: 'Optional programs by others that run on this Echo, each shut in by itself: another wake word engine, for instance. A plugin gets only what you accept when you install it, with the action button on the Echo.' },
  echos: { intro: 'Your Echos find each other on your Wi-Fi. Paired with their volume buttons, once, they work together: only the one that heard you best answers, and you can talk from one to another (Drop In).' },
  compare: { intro: 'Your Echos side by side. Click the value you want and it goes to the other Echos in that row. Nothing changes until you press Apply. AIs, their keys and connections are copied on the AI page, under Your other Echos.' },
  system: { intro: 'This Echo\'s name and network, updates, backups and troubleshooting.' },
};

const DIRECT_SUB = {
  mic_level: 'How loud your voice is sent to be understood',
  end_of_request: 'After this pause you are done. Answers wait as long',
  night_quieter: 'Timers and alarms ring as loud as by day',
  timer_stop_from_others: '"Stop" said to another Echo stops a timer or an alarm here too',
  https_verify: 'Makes sure a music server is the one it says it is',
  log_network: 'Connections, clock, network',
  ring_live: 'Try your ring designs on the Echo while you draw them',
  sound_detection: 'Notices smoke alarms, breaking glass, barking and more',
  wifi_motion: 'Notices movement from changes in the Wi-Fi signal',
  ultrasound_motion: 'Notices movement in the room with sound nobody hears',
  ambient_temperature: 'How warm the room is',
  sendspin_unpaired: 'Any Music Assistant server may play here',
};
const DIRECT_MASS = {                       // app.js massRow()
  title: 'Music by name', sub: 'Say “play Kind of Blue” or “play this in the kitchen too”',
  help: 'With this, the AIs find and play music in your Music Assistant, in any room it knows, and an Echo Show shows its library and queue. It needs a long-lived token: in Music Assistant, open your profile (the person icon), Long-lived tokens, Create, and paste it here.',
};
const DIRECT_HELP = {
  mic_level: 'How loud your voice is in what is sent to be turned into words. Raise it if quiet questions are misheard or cut off; lower it if loud speech comes out distorted. Default −26 dBFS.',
  noise_reduction: 'Takes steady background noise (fans, traffic, the dishwasher) out of what you say before it is turned into words. The wake word always gets the untouched sound. Try it if questions are misheard in a noisy room.',
  wake_sound_removal: 'Takes the wake sound back out of the recording, so you can speak straight on without waiting for the tone.',
  mute: 'Stops listening for the wake word. The mic-off button on the Echo is a separate, hardware mute: only the button can lift it.',
  do_not_disturb: 'A Show\'s screen goes dark after a minute, or to its clock, which still names the coding agents that wait for you. The ring pulses purple when you switch it on. By voice it can have an end: “leave me alone until tomorrow at eight”.',
  night_mode: 'Between the two times the Echo does what you pick here; in the morning everything is as it was before. What somebody changes during the night, by hand or by asking, stays, in the morning too. Timers and alarms ring as by day, reminders come at the night\'s volume, and mute is left alone.',
  night_quieter: 'How loud answers, reminders, music and the Echo\'s sounds are at night. Timers and alarms ring as loud as by day; a Bluetooth speaker keeps its own volume.',
  timer_ring: 'How long a finished timer rings before it gives up. All the way left: until someone stops it ("<wake word>, stop", or the action button). Default 1 min.',
  end_of_request: 'How soon the Echo takes it that you are done. It waits so long after you stop, and every answer comes that much later. If it cuts you off, choose Relaxed; if you like to think while you speak, Take your time. A long wait also gives a TV more time to talk into it. Off is the same as Normal here.',
  multi_press: 'Press the action button twice quickly to skip to the next track, three times for the previous one. The price: a single press waits about half a second to see whether another follows. Off by default.',
  stop_ends_listening: 'For when the Echo woke by mistake: "<wake word>, stop" then ends the listening at once, and nothing is sent. The cost: "<wake word>, stop the timer" no longer works as a question (say "cancel the timer"). Off by default.',
  stop_check: 'The wake word engine listens for "stop" right after the wake word, and sometimes hears it where nobody said it. With this on, "stop" only counts when you said nothing after it; anything longer goes to the AI. A ringing timer stops at once either way. On by default.',
  answer_by_voice: 'Lets you answer a ringing Drop In (with "After the action button") or a plugin\'s call by saying "<wake word>, answer" to the Echo that rings. Phone calls over Bluetooth can be answered that way anyway. The cost: a TV that says the same while it rings answers too. Off by default.',
  drop_in: 'Talk between two of your Echos, as Alexa\'s Drop In: ask for it ("drop in on the other Echo"), or use the Drop In button of an Echo on the Echos page. End it with the action button, "<wake word>, stop" or "hang up", on either Echo. The ring shows green meanwhile. Off: this Echo neither calls nor can be called. Only Echos paired with this one can call it, never with do not disturb on, the microphones off, or while it is in a live conversation.',
  duck_for_others: 'Turns this Echo\'s music down while another Echo near you answers, and back up when that one is done. An Echo in another room that did not hear you plays on. Needs the Echos paired and arbitration on (Echos page), on both. On by default.',
  timer_stop_from_others: 'While a timer or an alarm rings here, "<wake word>, stop" said to any other of your paired Echos stops it too, in whatever room that is: a "stop" for the music in the kitchen ends the alarm in the bedroom first. Set it on the Echo whose ring may be ended that way. Off by default.',
  timer_stop_any: 'While a timer rings, whatever you say after the wake word stops it. The cost: a question during the ring is not answered. An alarm rings on until you say "stop". Off by default.',
  screen_text: 'What you ask and the answer in large letters, and beside it a card with the weather, a list or the calendar when you ask for one. A long answer moves along with the voice. They fade a little after the answer; a tap or the next question takes them away at once. Others in the room can read them. The first setup of an AI switches this on.',
  screen_timers: 'Running timers in large digits, with their names and a bar of what is left; one that rings is orange and has a Stop button. A tap hides them until something changes. The screen stays on while they show. The first setup of an AI switches this on.',
  screen_clock: 'Where the screen would go dark, it shows the time and the date instead. A touch brings the face back. Off by default.',
  sendspin_unpaired: 'Lets any Music Assistant server on the network play here without pairing. Off: only one that was given this Echo\'s pairing token may play.',
  https_verify: 'Whether the Echo checks who it is talking to when a Music Assistant server uses https://. Leave it on, unless your own server has a certificate it made itself. The AIs and speech services are always checked.',
  log_music: 'Music, Bluetooth and volume in detail, for finding trouble. It goes off again by itself after a day.',
  log_network: 'The network\'s part of the log in detail, for finding trouble. It goes off again by itself after a day.',
  wake_engine: 'What listens for the wake word on the Echo. Amazon\'s engine hears it best. microWakeWord knows words anyone can train, and misses more; the one built in is replaced by the plugin of the same name.',
  speech_language: 'The language you and the others at home speak. The Echo finds the end of the wake word better when it knows; Automatic goes by the language on the AI page, under Hearing and speaking. This does not change the language of the answers: the AIs answer in the one you ask in.',
  sound_detection: 'Listens for smoke and CO alarms, breaking glass, barking, a crying baby, snoring, coughing, running water and beeping appliances. It all happens on the Echo; nothing is recorded or sent. Ask “What did you hear?”; more is under Senses on the AI page.',
  wifi_motion: 'Someone walking between the Echo and your Wi-Fi router changes how the Echo receives it. It shows movement, not whether somebody is there; it also sees through walls, and is sometimes wrong.',
  ultrasound_motion: 'The speaker sends out sound too high to hear, and the microphones listen for what comes back. It sees the room in front of the Echo, not behind walls.',
  ambient_temperature: 'The room\'s temperature, with the Echo\'s own warmth taken out. It changes slowly.',
  bluetooth_audio: 'Phones can pair with the Echo and play music on it. Say “Alexa, let my phone connect”, then pick the Echo in the phone\'s Bluetooth settings; the ring runs blue meanwhile. Phones paired before still connect while this is off.',
  bluetooth_calls: 'The Echo as your phone\'s speakerphone. Turn this on, then pair the phone (“Alexa, let my phone connect”); a phone paired before must be paired again. Calls then ring on the Echo too: answer and end them with the action button, or say "<wake word>, answer" and "hang up", and say "<wake word>, call …" with a number, or a name whose number it was asked to remember. Not for emergencies. A paired phone can turn on the Echo\'s microphone for a call: pair only your own.',
  bluetooth_speaker: 'Plays everything on the Bluetooth speaker that was paired with this Echo, instead of the Echo\'s own. Pairing another one needs Home Assistant.',
  bluetooth_speaker_stay_connected: 'Keeps the speaker connected when "Play on a Bluetooth speaker" is switched off, so switching it on again is quick.',
  ring_live: 'Lets the designer below show a design on the Echo\'s ring while you work on it, with "Show on the Echo". The Echo\'s own lights (listening, answering, timers, volume) always come first.',
  plugins: 'A plugin is a program its author keeps working: another wake word engine, for instance. It runs shut in by itself and gets only what you accept when you install it. Off: no plugin runs. While on and one is installed, the Echo asks the plugin index once a day which plugins were withdrawn.',
  online_updates: 'Release: finished versions. Beta: every new one as soon as it is built. The Echo looks once a day, at this project\'s page on GitHub, and says here and on the Overview when there is something new; nothing is installed until you press Install. Every version is checked to be genuine, and one that does not start is undone by itself. Off: it never looks.',
  kiosk_internet: 'Whether the Kiosk Satellite app may reach the internet, for its updates and for web pages it shows. On by default.',
  restart: 'Restarts the Echo, the same as pulling the plug and putting it back. It is gone for about a minute; nothing is forgotten.',
};

// Swaps the words in or out: HELP, SUB, PAGES and LAYOUT are app.js's
let directWas = null;
function directWords(on) {
  if (!directWas === !on) return;
  if (on) {
    directWas = { help: {}, sub: {}, pages: {}, layout: { ...LAYOUT } };
    for (const [k, help] of Object.entries(DIRECT_HELP)) if (HELP[k]) { directWas.help[k] = HELP[k]; HELP[k] = { ...HELP[k], help }; }
    const sub = { ...DIRECT_SUB };
    for (const { name, about } of state.settings.filter((s) => s.about)) {       // what a voice can change: the AIs' words for it (settings.c), and when it is over
      sub[name] = about; if (HELP['night_' + name]) sub['night_' + name] = about;
      directWas.help[name] = directWas.help[name] || HELP[name];
      HELP[name] = { ...HELP[name], status: () => { const end = homeEnd(name); return end && h('p', { class: 'help' }, end); } };
    }
    HELP.speech_language.status = undefined;              // how Home Assistant's time zone was read
    const found = HELP.online_updates.status; HELP.online_updates.status = () => found() || updStatus();
    for (const [k, t] of Object.entries(sub)) { directWas.sub[k] = SUB[k]; SUB[k] = t; }
    for (const p of PAGES) if (DIRECT_PAGES[p.id]) { directWas.pages[p.id] = p.intro; p.intro = DIRECT_PAGES[p.id].intro; }
    LAYOUT.lights = LAYOUT.lights.map((c) => (c.includes('ring_live') ? ['Ring designs', ...c.slice(1)] : c));
  } else {
    Object.assign(HELP, directWas.help); Object.assign(SUB, directWas.sub); Object.assign(LAYOUT, directWas.layout);
    for (const p of PAGES) if (p.id in directWas.pages) p.intro = directWas.pages[p.id];
    directWas = null;
  }
}

// What to press for the Echos in sight that are not paired yet (arb.c "the pairing gesture"): first on the one that is to
// take the key, then on the one that has it.  An Echo's hello says what its buttons are
function directPairing(out) {
  return out.map((o) => {
    const d = [...others.values()].find((x) => x.echo && x.echo.hello.node === o.node);
    const me = { name: 'this Echo', hello: echo.hello }, it = { name: peerLabel(o.node), hello: d ? d.echo.hello : {} };
    const [first, then] = o.state === 'older' ? [me, it] : [it, me];
    if ([me, it].some((e) => e.hello.codename === 'cupcake'))
      return callout('warn', h('p', {}, h('b', {}, `${it.name} is not paired with this Echo.`), ' An Echo Input has no volume buttons, and without Home Assistant they are the only way to pair.'));
    const show = [me, it].some((e) => e.hello.action === 'volume_keys');
    return callout('warn', h('p', {}, h('b', {}, `${it.name} is not paired with this Echo yet`), ', so both may answer you, and they cannot call each other. If both are yours, pair them once:'),
      h('ol', { class: 'ha-steps' }, h('li', {}, 'On ', h('b', {}, first.name), ', hold Volume up and Volume down together for 2 seconds, until it makes a sound.'),
        h('li', {}, 'Within two minutes, do the same on ', h('b', {}, then.name), '.'),
        h('li', {}, 'Both play the Bluetooth “connected” sound when it worked, and this note goes away.')),
      show ? h('p', { class: 'help' }, 'On an Echo Show, keep both volume buttons held: a short press is its action button instead.') : null,
      out.length > 1 ? h('p', { class: 'help' }, 'Pair one Echo at a time.') : null);
  });
}

// At the foot of Features: what Home Assistant would add, by name; nothing to switch, as nothing would come of it
function directNeedsCard() {
  const list = state.settings.filter((s) => directHides(s.name) && !DIRECT_ALWAYS.includes(s.name) && !(HELP[s.name] || {}).parent && (s.feature || SUB[s.name]) && !/_language$/.test(s.name));
  return list.length ? h('div', { class: 'card' }, dirFold('needs-ha', 'Needs Home Assistant', false, () => `${plural(list.length, 'more feature')}`, (el) => el.append(
    h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Home Assistant is free software for smart homes that runs on a computer of yours. These do something only when the Echo answers through it, so they are not on the pages here. How to switch is on the ',
      h('a', { href: '#/ai/dir-card-switch' }, 'AI page'), '.')),
    ...list.map((s) => h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, label(s))), h('p', { class: 'help' }, SUB[s.name])))))))
    : null;
}
