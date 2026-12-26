// Overview in direct mode: ready or not and why, who answers to which name, where speech is worked out, timers and
// reminders, the last trouble, and what to try.  What it shows is GET /api/direct (direct.js dirRefresh) and the page's
// state; the countdowns run here between two answers.  And the wake word's card on the Wake word page: picking the word is
// Home Assistant's select in the other modes.

let homeBox = null, homeTick = null, homeAsked = false, homeSig = '';

const homeWake = () => { const w = ((dir && dir.wake) || []).filter((x) => x.on); return w.length ? w[0].name.replace(/ \([a-zA-Z-]+\)$/, '') : 'Alexa'; };
const HOME_TROUBLE = {
  unreachable: ['could not be reached', 'It may be switched off, or the Echo is offline.'], key: ['did not accept its key', 'Put in a new key on the AI page.'],
  credit: ['has no credit left, or reached its spending limit', 'Top up or raise the limit at the service.'], busy: ['got too many requests', 'Wait a minute and ask again.'],
  model: ['does not know the model', 'Check the model\'s name on the AI page.'], down: ['has trouble of its own', 'There is nothing to repair here: try again later.'],
  refused: ['did not take the request', 'Its own words are on the AI page.'], odd: ['gave an answer the Echo did not understand', 'Test it on the AI page.'], cut: ['was interrupted', ''],
};
const homeWho = (who) => who === 'Listening' ? 'The service that hears you' : who === 'Speaking' ? 'The service that speaks' : who;
const dirAgo = (s) => s < 90 ? 'just now' : s < 5400 ? `${Math.round(s / 60)} minutes ago` : s < 172800 ? `${Math.round(s / 3600)} hours ago` : `${Math.round(s / 86400)} days ago`;

// What keeps the Echo from answering, the first thing first: [what, what to do, where]
function homeMissing() {
  const has = (s) => s.has_key || s.url, out = [];
  if (settingValue('mute')) out.push(['The microphones are off', 'Switch Mute off below, or press the microphone button on the Echo.', null]);
  if (!dir.routes.length) out.push(['No AI yet', 'Add the one that should answer.', '#/ai']);
  if (!has(dir.listen)) out.push(['Nothing turns your voice into words yet', 'Set up “Listening” on the AI page.', '#/ai']);
  if (!has(dir.speak)) out.push(['Nothing reads the answers aloud yet', 'Set up “Speaking” on the AI page.', '#/ai']);
  if (state.clock && state.clock.warn) out.push(['The Echo does not know the time yet', 'It asks the internet for it: check that it is online.', '#/system/clock']);
  return out;
}

function homeStatus() {
  const bad = homeMissing(), t = dir.trouble, r = dir.routes[0], word = homeWake();
  const [cls, ic, title, text] = bad.length ? ['bad', 'warn', 'Not ready', bad[0][0] + '.'] : t ? ['warn', 'warn', 'Something went wrong last time', `${homeWho(t.who)} ${(HOME_TROUBLE[t.what] || ['failed'])[0]}.`]
    : ['ok', 'check', 'Ready', `Say “${word}”, then ask. ${r.title} answers.`];
  const row = (label, val, sub, ctl) => h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, label), h('div', { class: 'row-val' }, val), sub ? h('p', { class: 'help' }, sub) : null), ctl ? h('div', { class: 'ctl btns' }, ctl) : null);
  const named = dir.routes.slice(1).filter((x) => x.names.length), own = r ? r.names : [];
  const says = (n) => n.map((x) => `“${x}”`).join(' or ');
  const where = { home: 'At home', cloud: 'In the cloud' }, both = dir.hears === dir.speaks;
  // the second service stands in while the first is down: not where it was meant to go
  const first = (w) => { const b = dir[w].backup; return !b ? dir[w] : dir.wish && dir[w].home !== (dir.wish === 'home') && b.home === (dir.wish === 'home') ? b : dir[w]; };
  const stands = ['listen', 'speak'].some((w) => dir[w].backup && (first(w).home ? 'home' : 'cloud') !== (w === 'listen' ? dir.hears : dir.speaks));
  return h('div', { class: 'card home-now' },
    h('div', { class: 'home-head ' + cls, role: 'status' }, h('span', { class: 'home-ic' }, icon(ic)), h('div', { class: 'grow' }, h('h3', {}, title), h('p', {}, text))),
    bad.map(([what, how, href], i) => h('div', { class: 'row info' }, h('div', { class: 'row-t' }, i ? h('div', { class: 'row-label' }, what) : null, h('p', { class: 'help' }, how)), href ? h('div', { class: 'ctl' }, h('a', { class: 'home-go', href }, 'Set up')) : null)),
    r ? row('Who answers', r.title, own.length ? `When you say no name, or ${says(own)}` : 'When you say no name') : null,
    named.map((x) => row(null, x.title, `When you say ${says(x.names)} first`)),
    dir.hears && !bad.length ? row('Your speech is handled', both ? where[dir.hears] : `Hearing: ${where[dir.hears].toLowerCase()} · Speaking: ${where[dir.speaks].toLowerCase()}`,
      (stands ? 'The service that comes first did not answer lately, so the second one stands in. ' : '')
      + (both && dir.hears === 'home' ? 'Your voice stays in your home. The words of a question go to the AI that answers.' : both ? 'The sound of your question goes to an online service, after the wake word only.' : 'After the wake word only.')) : null,
    row('Last trouble', t ? `${homeWho(t.who)} ${(HOME_TROUBLE[t.what] || ['failed'])[0]}` : 'None', t ? `${big(dirAgo(t.ago_s))}. ${(HOME_TROUBLE[t.what] || ['', ''])[1]} It goes away once a question is answered.` : null,
      t ? h('a', { class: 'home-go', href: '#/ai' }, 'Look') : null));
}

const big = (s) => s && s[0].toUpperCase() + s.slice(1);
const homeLeft = (s) => { const n = Math.max(0, Math.round(s)), p = (x) => String(x).padStart(2, '0'); return n >= 3600 ? `${Math.floor(n / 3600)}:${p(Math.floor(n % 3600 / 60))}:${p(n % 60)}` : `${Math.floor(n / 60)}:${p(n % 60)}`; };
function homeWhen(t, repeat) {
  const d = new Date(t), day = (x) => new Date(x).toDateString(), clock = d.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
  const date = day(t) === day(Date.now()) ? 'Today' : day(t) === day(Date.now() + 86400000) ? 'Tomorrow' : d.toLocaleDateString([], { weekday: 'long', day: 'numeric', month: 'long' });
  return { no: `${date} at ${clock}`, daily: `Every day at ${clock}, next ${date.toLowerCase()}`, weekdays: `Monday to Friday at ${clock}`, weekly: `Every ${d.toLocaleDateString([], { weekday: 'long' })} at ${clock}` }[repeat] || `${date} at ${clock}`;
}
function homeTimers() {
  const gone = async (n, what) => { try { await dirPost(`cancel ${n}`); toast(`${what} cancelled`); } catch (e) { toast(errText(e)); dirRefresh(); } };
  const list = [...dir.timers].sort((a, b) => a.left_s - b.left_s);
  return titled('Timers and reminders', ...list.map((t) => {
    const end = dirAt + t.left_s * 1000, timer = t.kind === 'timer', name = t.text || 'Timer';
    return h('div', { class: 'row info home-timer' }, h('span', { class: 'home-kind' }, icon(timer ? 'timer' : 'bell')), h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, timer && t.text ? `${big(t.text)} timer` : big(name)),
      h('div', { class: 'row-val' }, timer ? h('span', { class: 'home-left', 'data-end': String(end) }, homeLeft((end - Date.now()) / 1000)) : null, h('span', { class: 'row-val-sub' }, timer ? `rings at ${new Date(end).toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' })}` : homeWhen(end, t.repeat)))),
      h('div', { class: 'ctl' }, h('button', { class: 'small', 'data-k': `cancel ${t.number}`, 'aria-label': `Cancel ${timer ? 'the timer' : 'the reminder'} ${t.text}`, onclick: () => gone(t.number, timer ? 'Timer' : 'Reminder') }, 'Cancel')));
  }), list.length ? null : h('div', { class: 'row info' }, h('p', { class: 'help' }, `None are running. Say “${homeWake()}, set a timer for ten minutes” or “remind me at eight tomorrow to take the bins out”.`)),
  list.length > 1 ? h('div', { class: 'card-foot' }, h('button', { class: 'small', 'data-k': 'cancel 0', onclick: async () => { if (await ask({ title: 'Cancel all of them?', ok: 'Cancel them all', danger: true, body: [`${plural(list.length, 'timer or reminder', 'timers and reminders')} will not come.`] })) gone(0, 'All'); } }, 'Cancel all…')) : null);
}

function homeTry() {
  const w = homeWake(), talks = dir.routes.find((r) => r.live && r.live.on), named = dir.routes.slice(1).find((r) => r.names.length), bright = dir.routes[0];
  const list = [['what is the time in Tokyo?', 'any question'], ['set a pasta timer for nine minutes', 'then: “how long is left?”'], ['remind me every weekday at seven to take my vitamins', 'spoken aloud'],
    [dir.place ? 'do I need an umbrella tonight?' : 'what is the weather in Paris?', dir.place ? `for ${dir.place.split(',')[0]}` : 'or add your town on the AI page'], ['a bit louder', 'or “volume thirty”'],
    talks ? [`talk to ${talks.names[0] || talks.title}`, 'a conversation; “stop” ends it'] : null,
    named && bright ? [`${named.names[0]}, why is the sky blue?`, `${named.title} answers this one`] : null, ['stop', 'ends a ringing timer, an answer or music']].filter(Boolean);
  return titled('Try saying', h('ul', { class: 'home-say' }, list.map(([say, more]) => h('li', {}, h('b', {}, `“${w}, ${say}”`), h('span', {}, more)))));
}

function directHome(el) {
  ovTiles = null; homeSig = '';
  const top = h('div', { class: 'card home-now' }, h('div', { class: 'home-head' }, h('span', { class: 'home-ic' }), h('div', { class: 'grow' }, h('h3', {}, 'Looking…'), h('p', {}, 'Asking the Echo how it is.'))));
  homeBox = { now: h('div', {}, top), timers: h('div', { id: 'home-timers' }, titled('Timers and reminders', h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…')))), say: h('div', {}), tiles: h('div', { class: 'tiles' }) };
  ovEchos = h('div', { class: 'card hidden' });
  // two columns of their own, not flow(): a card that grows by a line must not send the others across
  el.append(h('div', { class: 'home' }, h('div', {}, homeBox.now, homeBox.timers), h('div', {}, titled('Quick controls',
    overviewRow('volume', 'Volume', () => (settingValue('separate_volumes') ? 'The music volume; the others are on the Sound page' : 'Everything the Echo plays')),
    overviewRow('mute', 'Mute', 'Stops listening for the wake word'),
    overviewRow('wake_sound', 'Wake sound', () => ({ off: 'No tone when the Echo starts listening', auto: 'A tone only when you pause after the wake word' })[settingValue('wake_sound')] || 'A tone when the Echo starts listening')),
  homeBox.say, ovEchos)), homeBox.tiles);
  if (!homeTick) homeTick = setInterval(() => {
    if (curPage !== 'overview' || document.hidden) return;
    let over = false;
    for (const e of document.querySelectorAll('.home-left')) { const s = (e.dataset.end - Date.now()) / 1000; e.textContent = homeLeft(s); if (s <= 0) over = true; }
    if (over && !homeAsked) { homeAsked = true; dirRefresh(); }
  }, 1000);
  directHomePaint();
}

function directHomePaint() {
  if (!homeBox || !state || !state.direct) return;
  const tile = (ic, name, value, sub, href) => h(href ? 'a' : 'div', { class: 'tile', href: href || null, 'data-k': name }, h('span', { class: 'tile-l' }, h('span', { class: 'tile-ic' }, icon(ic)), name), h('span', { class: 'tile-v' }, value), sub ? h('span', { class: 'tile-s' }, sub) : null);
  const w = state.wifi, d = state.diag;
  keepFocus(homeBox.tiles, () => homeBox.tiles.replaceChildren(...[
    tile('wifi', 'Wi-Fi', w && w.ssid ? w.ssid : 'Not known yet', (w && w.ip) || location.hostname, '#/system/wifi'),
    tile('sliders', 'Software', state.device.version, 'hassmic, direct mode', '#/system'),
    d.soc_temp !== null ? tile('thermo', 'Chip temperature', `${Math.round(d.soc_temp)} °C`, d.cpu !== null ? `Busy: ${d.cpu} %` : null) : d.cpu !== null ? tile('wave', 'Processor', `${d.cpu} %`, 'how busy it is') : null].filter(Boolean)));
  ovEchos.classList.toggle('hidden', !others.size);
  if (others.size) keepFocus(ovEchos, drawOvEchos);
  if (!dir) return;
  // drawn anew only when it says something else: nothing moves under the hand, and a screen reader is not told twice
  const sig = JSON.stringify([dir.routes, dir.listen, dir.speak, dir.hears, dir.speaks, dir.wish, dir.place, dir.wake, dir.trouble && [dir.trouble.who, dir.trouble.what, dirAgo(dir.trouble.ago_s)],
    dir.timers.map((t) => [t.number, t.text, Math.round((dirAt / 1000 + t.left_s) / 5)]), settingValue('mute'), state.clock && state.clock.warn]);
  if (sig === homeSig) return;
  homeSig = sig; homeAsked = false;
  for (const [box, draw] of [[homeBox.now, homeStatus], [homeBox.timers, homeTimers], [homeBox.say, homeTry]]) keepFocus(box, () => box.replaceChildren(draw()));
}

// ---------------------------------------------------------------- the Wake word page: which word

let wakeWordBox = null;
function directWakeCard() { wakeWordBox = h('div', { id: 'wake-word' }); directWakePaint(); return wakeWordBox; }
function directWakePaint() {
  if (!wakeWordBox) return;
  const words = (dir && dir.wake) || [], on = words.filter((w) => w.on).map((w) => w.id);
  const pick = async (id) => { try { await dirPost(`wake ${id}`); toast(`The Echo listens for “${homeWake()}” now`); } catch (e) { toast(errText(e)); } };
  const sel = h('select', { id: 'wake-pick', 'data-k': 'wake', disabled: words.length < 2, onchange: () => pick(sel.value) }, words.filter((w) => !w.live).map((w) => h('option', { value: w.id }, w.name)));
  if (on.length) sel.value = on[0];
  const amazon = settingValue('wake_engine') === undefined || settingValue('wake_engine') === 'amazon';
  keepFocus(wakeWordBox, () => wakeWordBox.replaceChildren(titled('Wake word', h('div', { class: 'row val' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('label', { for: 'wake-pick' }, 'The Echo listens for')),
    h('p', { class: 'help' }, !dir ? 'Reading…' : words.some((x) => x.live) ? `Say this word first, then your question. “${words.find((x) => x.live).name}” starts a live conversation (AI page)` : words.length > 1 ? 'Say this word first, then your question' : amazon ? ['This is the only one on the Echo. Amazon\'s others (Echo, Computer, …) come with ', h('a', { href: '#/models/davs' }, 'Download from Amazon'), '.'] : 'This is the only one its engine has.')), h('div', { class: 'ctl' }, sel)))));
}

// ---------------------------------------------------------------- Music Assistant's pairing token (the Music page)

// Home Assistant hands Music Assistant this token by itself; without it, it is copied from here (web.c direct_api "pairing")
function pairRow() {
  return infoRow('Pair with Music Assistant', 'Music Assistant asks for this Echo\'s pairing token once',
    'Music Assistant finds the Echo by itself. When you add it there, it asks for the token "printed on the device": this is it. Whoever has the token can play music on this Echo, so give it to your own Music Assistant only.',
    h('button', { id: 'pair-token', onclick: pairShow }, 'Show token'));
}

async function pairShow() {
  let res;
  try { res = await echo.call('POST', '/api/direct', 'pairing'); } catch (e) { toast(errText(e)); return; }
  const j = res.json().pairing;
  // sealed for this browser: opened under the counter of this request and the answer's nonce
  const token = new TextDecoder().decode(seal2(echo.k, res.ctr, unhex(j.sealed), 'hassmic seal back 3', unhex(j.nonce)));
  const m = modal('Pair with Music Assistant', 'pair');
  const box = h('textarea', { id: 'pair-text', rows: 4, style: 'width: 100%', readonly: '', spellcheck: 'false', 'aria-label': 'Pairing token', onfocus: () => box.select() });
  box.value = token;
  m.body.append(h('p', {}, 'Copy this and paste it where Music Assistant asks for the pairing token.'), h('div', { class: 'field' }, box));
  // (a page over plain HTTP has no navigator.clipboard)
  m.foot.append(h('button', { class: 'primary', onclick: () => { box.focus(); box.select(); toast(document.execCommand('copy') ? 'Copied' : 'Press Ctrl+C to copy it'); } }, 'Copy'),
    h('button', { onclick: () => m.dlg.close() }, 'Done'));
  m.show(); box.focus();
}
