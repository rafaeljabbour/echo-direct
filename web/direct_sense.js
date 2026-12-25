// The AI page's card "Senses" (direct_sense.c): what the Echo notices by itself right now, the switches of those senses (the
// ordinary settings, settings.c), and the phone alert.  GET /api/sense says of the phone's address only its server.

let sense = null, senseTimer = null, senseAsked = 0;

const SENSE_SOUND = { smoke_or_co_alarm: 'Smoke or CO alarm', glass_break: 'Breaking glass', dog_bark: 'Barking', baby_cry: 'Crying baby', snoring: 'Snoring', cough: 'Coughing',
  water: 'Running water', beeping_appliance: 'Beeping appliance' };
const senseAgo = (s) => s < 60 ? 'just now' : s < 5400 ? `${Math.round(s / 60)} min ago` : `${Math.round(s / 3600)} h ago`;
const senseMoves = (m) => m.now === 1 ? 'Something moves' : m.now === 0 ? (m.ago_s >= 0 ? `Still, last movement ${senseAgo(m.ago_s)}` : 'Still, nothing moved yet') : 'No readings yet';

const senseCard = directCard({
  id: 'sense', title: 'Senses', order: 30, open: false,
  summary: () => {
    if (!sense) return '';
    const on = [sense.wifi_motion.on || sense.ultrasound_motion.on ? 'motion' : '', sense.sound.on ? 'sounds' : '', sense.temperature.on ? 'temperature' : '', sense.phone.set ? 'phone alerts' : ''].filter(Boolean);
    return on.length ? `On: ${on.join(', ')}` : 'Motion and sounds are off';
  },
  render: (el) => {
    if (!sense) { el.append(h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…'))); return; }
    el.append(...[
      h('div', { class: 'row info' }, h('p', { class: 'help' }, sense.running ? 'The AIs can use these: “Is it dark in here?”, “Did anything move?”, “What did you hear?” It is all worked out on the Echo itself; an AI gets it only when somebody asks.'
        : 'The Echo answers through Home Assistant now, which has these sensors of its own. What follows works when the Echo answers directly.')),
      senseRow('Light', sense.light ? `${sense.light.lux} lux, ${sense.light.looks}` : 'No reading', 'From the light sensor.'),
      sense.wifi_motion.have && senseRow('Wi-Fi motion', sense.wifi_motion.on ? senseMoves(sense.wifi_motion) : 'Off',
        'Notices somebody walking between the Echo and your router, also behind a wall. It does not see people who sit still, and is sometimes wrong.', senseSwitch('wifi_motion', 'Wi-Fi motion')),
      sense.ultrasound_motion.have && senseRow('Ultrasound motion', sense.ultrasound_motion.on ? senseMoves(sense.ultrasound_motion) : 'Off', 'Notices movement in front of the Echo, with sound too high to hear.', senseSwitch('ultrasound_motion', 'Ultrasound motion')),
      sense.sound.have && senseRow('Sound detection', senseHeard(), 'Listens for smoke and CO alarms, breaking glass, barking and a few more. The sound stays on the Echo and is not kept. The Echo says so when it hears an alarm or breaking glass. It cannot listen while it plays something itself.',
        senseSwitch('sound_detection', 'Sound detection')),
      sense.temperature.have && senseRow('Temperature', sense.temperature.on ? (sense.temperature.c === null ? 'No reading yet' : `${sense.temperature.c} °C`) : 'Off', 'The room\'s, as the Echo works it out.', senseSwitch('ambient_temperature', 'Temperature')),
      senseRow('Wi-Fi signal', sense.wifi ? `${sense.wifi.is[0].toUpperCase()}${sense.wifi.is.slice(1)} (${sense.wifi.dbm} dBm)` : 'No reading', 'How well the Echo receives your router.'),
      sensePhoneRow(),
    ].filter(Boolean));
  },
});

const senseRow = (label, val, help, ...ctl) => h('div', { class: 'row info' },
  h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, label), h('div', { class: 'row-val' }, val), h('p', { class: 'help' }, help)),
  ctl.length ? h('div', { class: 'ctl btns' }, ...ctl) : null);

function senseHeard() {
  const s = sense.sound;
  if (!s.on) return s.failed ? 'Off: its model did not load' : 'Off';
  if (sense.muted) return 'The microphones are off';
  return s.heard.length ? s.heard.slice(0, 4).map((x) => `${SENSE_SOUND[x.what] || x.what}${x.times > 1 ? ` (${x.times} times)` : ''}, ${senseAgo(x.ago_s)}`).join(' · ') : 'Listening, nothing heard yet';
}

// The switch of an ordinary setting, without the words set() has about Home Assistant
function senseSwitch(name, label) {
  const i = h('input', { type: 'checkbox', id: `sense-${name}`, role: 'switch', 'aria-label': label });
  i.checked = !!settingValue(name);
  i.onchange = async () => {
    try { const r = (await echo.call('POST', '/api/set', `${name}=${i.checked ? 'on' : 'off'}\n`)).json(); if (r.errors) toast(r.errors.trim()); }
    catch (e) { toast(errText(e)); }
    await load().catch(() => {});
    senseRead();
  };
  return h('label', { class: 'switch' }, i, h('span'));
}

function sensePhoneRow() {
  const p = sense.phone, l = p.last;
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Alert on your phone'), h('div', { class: 'row-val' }, p.set ? `On, through ${p.goes_to}` : 'Off'),
      h('p', { class: 'help' }, 'Sends a short text when the Echo hears an alarm or breaking glass. A convenience, not a safety device: it can miss a sound, be wrong, or be offline. Keep real smoke and CO alarms.'),
      l && h('p', { class: 'help dir-test ' + (l.busy ? '' : l.ok ? 'ok' : 'bad'), role: 'status' }, l.busy ? 'Sending…' : h('b', {}, l.ok ? `Sent ${senseAgo(l.ago_s)}` : `Not sent ${senseAgo(l.ago_s)}`), !l.busy && l.text ? `: ${l.text}` : '')),
    h('div', { class: 'ctl btns' }, p.set ? h('button', { onclick: () => sensePost('test') }, 'Test') : null, h('button', { onclick: sensePhoneForm }, p.set ? 'Change…' : 'Set up…'),
      p.set ? h('button', { onclick: async () => { if (await ask({ title: 'Remove the phone alert?', ok: 'Remove', danger: true, body: ['Its address goes from the Echo.'] })) senseSave('').then(() => toast('Removed'), (e) => toast(errText(e))); } }, 'Remove') : null));
}
function sensePhoneForm() {
  const url = dirInput('sense-phone', '', { type: 'password', placeholder: 'https://ntfy.sh/a-long-word-only-you-know' });
  const f = dirForm('Alert on your phone', async () => {
    const v = url.value.trim();
    if (!/^https?:\/\/[^\s@#/]+\/[^\s@#]+$/.test(v)) { url.focus(); return 'That is not a whole address: it starts with https:// and ends with your topic.'; }
    await senseSave(v); toast('Saved. Press Test to try it');
    return null;
  });
  f.show(h('div', { class: 'field' }, h('label', { for: 'sense-phone' }, 'Address'), url,
    h('p', { class: 'help' }, 'With the free app ', dirLink('https://ntfy.sh', 'ntfy'), ': install it on the phone, subscribe to a topic with a long name nobody can guess, and type https://ntfy.sh/ and that name here. A server of your own works too.'),
    h('p', { class: 'help' }, 'Whoever knows the address can read the alerts, so the Echo treats it like a password: sent sealed, never shown again. The texts pass through that server.')));
  url.focus();
}

async function sensePost(body) {
  try { sense = (await echo.call('POST', '/api/sense', body)).json(); senseCard.redraw(); senseNext(); } catch (e) { toast(errText(e)); }
}
async function senseSave(phone) {
  sense = (await echo.call('POST', '/api/sense', (ctr) => `save ${hex(seal2(echo.k, ctr, enc.encode(JSON.stringify({ phone })), 'hassmic seal 2'))}`)).json();
  senseCard.redraw();
}
// Read again while the page is open: often while the card is unfolded, as movement comes and goes
async function senseRead() {
  const n = ++senseAsked;
  try { const s = (await echo.call('GET', '/api/sense')).json(); if (n === senseAsked) { sense = s; senseCard.redraw(); } } catch (e) { /* the next look */ }
  if (n === senseAsked) senseNext();
}
function senseNext() {
  clearTimeout(senseTimer);
  if (curPage !== 'ai') return;
  senseTimer = setTimeout(() => document.hidden ? senseNext() : senseRead(), sense && sense.phone.last && sense.phone.last.busy ? 700 : dirOpen.get('sense') ? 3000 : 15000);
}
directReady(senseRead);
