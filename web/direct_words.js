// The settings page's words in direct mode (state.direct, from the Echo): what is written for Home Assistant says here what
// it does without it, and what does nothing without it is off its page and named once, on Features.  app.js build() calls
// directWords() before it draws; in Home Assistant mode everything is as app.js has it.

// Settings that only Home Assistant, or the Echo network it carries the key for, makes use of (main.c: struct proto's calls
// that proto_direct.c has not got; arb_start needs arb_send).  The value: whether it is of use all the same
const DIRECT_NEEDS_HA = {
  wake_events: null, request_text: null, whisper_detection: null, audio_jack: null, bluetooth_proxy: null, ring_rotation: null,
  arbitration: null, arbitration_ring: null, arbitration_mode: null, arbitration_window_auto: null, arbitration_window: null, arbitration_offset: null,
  timer_stop_from_others: null, duck_for_others: null, drop_in: null, drop_in_answer: null,
  bluetooth_announcements: null, bluetooth_announcement_language: null,      // Home Assistant's voice says them
  online_updates: null,                                                     // update_start: proto_esphome.c
  do_not_disturb: () => !!state.screen,                                     // a Show's screen sleeps sooner; there are no announcements
  bluetooth_speaker: () => !!settingValue('bluetooth_speaker'),             // finding one takes Home Assistant's switch; one paired before plays on
  bluetooth_speaker_delay: () => !!settingValue('bluetooth_speaker'), bluetooth_speaker_keep_awake: () => !!settingValue('bluetooth_speaker'),
  bluetooth_speaker_stay_connected: () => !!settingValue('bluetooth_speaker'),
};
// No use for a switch: direct mode always asks for the time, and reads these two whenever it is asked (Senses, AI page)
const DIRECT_ALWAYS = ['internet_time', 'light_sensor', 'wifi_signal'];
const directHides = (name) => !!(state && state.direct) && (DIRECT_ALWAYS.includes(name)
  || (name in DIRECT_NEEDS_HA && !(DIRECT_NEEDS_HA[name] && DIRECT_NEEDS_HA[name]())));

const DIRECT_PAGES = {
  overview: { intro: 'Is it ready, who answers, and what is running.' },
  ai: { intro: 'Which AIs the Echo asks, how it hears and speaks, and what it knows about your home. Say a name after the wake word to pick an AI.' },
  wake: { intro: 'The word that wakes the Echo, and what listens for it. Until it hears that word, nothing leaves the Echo.' },
  sound: { intro: 'How loud the Echo is, and how it sounds.' },
  media: { intro: 'Play music from your phone over Bluetooth, or from Music Assistant if you have it. To pair a phone, say “Alexa, let my phone connect”.' },
  features: { intro: 'Optional extras. The AIs can use what is on here: ask “Is it dark in here?” or “Did anything move?”.' },
  radio: { intro: 'For smart home experts: the Echo\'s Thread and Zigbee radio, for Home Assistant or Zigbee2MQTT on a computer of yours. Talking to the Echo does not need it.', nav: 'This Echo' },
  plugins: { intro: 'Optional programs by others that run on this Echo, each shut in by itself: another wake word engine, for instance. A plugin gets only what you accept when you install it, with the action button on the Echo.' },
  echos: { intro: 'The settings pages of your other Echos. Each Echo answers for itself: put two in one room, and both answer.' },
};

const DIRECT_SUB = {
  mic_level: 'How loud your voice is sent to be understood',
  do_not_disturb: 'The screen goes dark sooner',
  wake_word_in_request: 'The wake word is sent along with your question',
  https_verify: 'Makes sure a music server is the one it says it is',
  log_network: 'Connections, clock, network',
  ring_live: 'Try your ring designs on the Echo while you draw them',
  sound_detection: 'Notices smoke alarms, breaking glass, barking and more',
  wifi_motion: 'Notices movement from changes in the Wi-Fi signal',
  ultrasound_motion: 'Notices movement in the room with sound nobody hears',
  ambient_temperature: 'How warm the room is',
  answer_by_voice: '"<wake word>, answer" picks up a plugin\'s call',
  sendspin_unpaired: 'Any Music Assistant server may play here',
};
const DIRECT_HELP = {
  mic_level: 'How loud your voice is in what is sent to be turned into words. Raise it if quiet questions are misheard or cut off; lower it if loud speech comes out distorted. Default −26 dBFS.',
  noise_reduction: 'Takes steady background noise (fans, traffic, the dishwasher) out of what you say before it is turned into words. The wake word always gets the untouched sound. Try it if questions are misheard in a noisy room.',
  wake_sound_removal: 'Takes the wake sound back out of the recording, so you can speak straight on without waiting for the tone.',
  mute: 'Stops listening for the wake word. The mic-off button on the Echo is a separate, hardware mute: only the button can lift it.',
  do_not_disturb: 'The ring pulses purple when you switch it on, and the screen goes dark after a minute. Timers and reminders still come.',
  timer_ring: 'How long a finished timer rings before it gives up. All the way left: until someone stops it ("<wake word>, stop", or the action button). Default 1 min.',
  wake_word_in_request: 'Sends the wake word along: "Alexa, what is the time" instead of "what is the time". Nothing of your first word can be cut off then. The AIs understand it either way. Off by default.',
  end_of_request: 'How soon the Echo takes it that you are done. Relaxed waits 1.25 s after you stop, Normal 0.7 s, Aggressive 0.45 s. If it cuts you off, choose Relaxed. Off is the same as Normal here.',
  multi_press: 'Press the action button twice quickly to skip to the next track, three times for the previous one. The price: a single press waits about half a second to see whether another follows. Off by default.',
  stop_ends_listening: 'For when the Echo woke by mistake: "<wake word>, stop" then ends the listening at once, and nothing is sent. The cost: "<wake word>, stop the timer" no longer works as a question (say "cancel the timer"). Off by default.',
  stop_check: 'The wake word engine listens for "stop" right after the wake word, and sometimes hears it where nobody said it. With this on, "stop" only counts when you said nothing after it; anything longer goes to the AI. A ringing timer stops at once either way. On by default.',
  answer_by_voice: 'Lets you answer a ringing call of a plugin by saying "<wake word>, answer". Phone calls over Bluetooth can be answered that way anyway.',
  timer_stop_any: 'While a timer rings, whatever you say after the wake word stops it. The cost: a question during the ring is not answered. Off by default.',
  screen_clock: 'Where the screen would go dark, it shows the time and the date instead. A touch brings the face back. Off by default.',
  sendspin_unpaired: 'Lets any Music Assistant server on the network play here without pairing. Off: only one that was given this Echo\'s pairing token may play.',
  https_verify: 'Whether the Echo checks who it is talking to when a Music Assistant server uses https://. Leave it on, unless your own server has a certificate it made itself. The AIs and speech services are always checked.',
  log_music: 'Music, Bluetooth and volume in detail, for finding trouble. It goes off again by itself after a day.',
  log_network: 'The network\'s part of the log in detail, for finding trouble. It goes off again by itself after a day.',
  wake_engine: 'What listens for the wake word on the Echo. Amazon\'s engine hears it best. microWakeWord knows words anyone can train, and misses more; the one built in is replaced by the plugin of the same name.',
  speech_language: 'The language you and the others at home speak. The Echo finds the end of the wake word better when it knows; Automatic goes by the wake word (“Alexa”: English). This does not change the language of the answers: the AIs answer in the one you ask in.',
  sound_detection: 'Listens for smoke and CO alarms, breaking glass, barking, a crying baby, snoring, coughing, running water and beeping appliances. It all happens on the Echo; nothing is recorded or sent. Ask “What did you hear?”; more is under Senses on the AI page.',
  wifi_motion: 'Someone walking between the Echo and your Wi-Fi router changes how the Echo receives it. It shows movement, not whether somebody is there; it also sees through walls, and is sometimes wrong.',
  ultrasound_motion: 'The speaker sends out sound too high to hear, and the microphones listen for what comes back. It sees the room in front of the Echo, not behind walls.',
  ambient_temperature: 'The room\'s temperature, with the Echo\'s own warmth taken out. It changes slowly.',
  bluetooth_audio: 'Phones can pair with the Echo and play music on it. Say “Alexa, let my phone connect”, then pick the Echo in the phone\'s Bluetooth settings; the ring runs blue meanwhile. Phones paired before still connect while this is off.',
  bluetooth_calls: 'The Echo as your phone\'s speakerphone. Turn this on, then pair the phone (“Alexa, let my phone connect”); a phone paired before must be paired again. Calls then ring on the Echo too: answer and end them with the action button, or say "<wake word>, answer" and "hang up". A paired phone can turn on the Echo\'s microphone for a call: pair only your own.',
  bluetooth_speaker: 'Plays everything on the Bluetooth speaker that was paired with this Echo, instead of the Echo\'s own. Pairing another one needs Home Assistant.',
  bluetooth_speaker_stay_connected: 'Keeps the speaker connected when "Play on a Bluetooth speaker" is switched off, so switching it on again is quick.',
  ring_live: 'Lets the designer below show a design on the Echo\'s ring while you work on it, with "Show on the Echo". The Echo\'s own lights (listening, answering, timers, volume) always come first.',
  plugins: 'A plugin is a program its author keeps working: another wake word engine, for instance. It runs shut in by itself and gets only what you accept when you install it. Off: no plugin runs. While on and one is installed, the Echo asks the plugin index once a day which plugins were withdrawn.',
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
    HELP.speech_language.status = undefined;              // how Home Assistant's time zone was read
    for (const [k, t] of Object.entries(DIRECT_SUB)) { directWas.sub[k] = SUB[k]; SUB[k] = t; }
    for (const p of PAGES) if (DIRECT_PAGES[p.id]) { directWas.pages[p.id] = p.intro; p.intro = DIRECT_PAGES[p.id].intro; }
    LAYOUT.lights = LAYOUT.lights.map((c) => (c.includes('ring_live') ? ['Ring designs', ...c.slice(1)] : c));
  } else {
    Object.assign(HELP, directWas.help); Object.assign(SUB, directWas.sub); Object.assign(LAYOUT, directWas.layout);
    for (const p of PAGES) if (p.id in directWas.pages) p.intro = directWas.pages[p.id];
    directWas = null;
  }
}

// At the foot of Features: what Home Assistant would add, by name; nothing to switch, as nothing would come of it
function directNeedsCard() {
  const list = state.settings.filter((s) => directHides(s.name) && !DIRECT_ALWAYS.includes(s.name) && !(HELP[s.name] || {}).parent && (s.feature || SUB[s.name]) && !/_language$/.test(s.name));
  return list.length ? dirFold('needs-ha', 'Needs Home Assistant', false, () => `${plural(list.length, 'more feature')}`, (el) => el.append(
    h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Home Assistant is free software for smart homes that runs on a computer of yours. These do something only when the Echo answers through it, so they are not on the pages here. How to switch is on the ',
      h('a', { href: '#/ai/dir-card-switch' }, 'AI page'), '.')),
    ...list.map((s) => h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, label(s))), h('p', { class: 'help' }, SUB[s.name]))))))
    : null;
}
