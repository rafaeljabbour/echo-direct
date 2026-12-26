// Direct mode (proto_direct.c, docs/direct.md): which AIs the Echo talks to by itself and by which names, the services
// that turn speech into words and back, and whether the Echo answers this way or through Home Assistant.  Everything
// comes from GET /api/direct, which says of a key only whether there is one.  A change sends all of it (POST "save"),
// sealed; a key that was not typed again is named by the entry that has it ("keep"), and the Echo refuses that for
// another address than the key was given for.

let dir = null, dirAt = 0, dirSig = '', dirBox = null, dirCardBox = null, dirMoreBox = null, dirFolds = [], dirPoll = null, dirSeen = 0;

// A card of another file on the AI page.  web/direct_*.js registers it, once, at its top level:
//
//   directCard({
//     id: 'sense',                 its own word, a-z and -: the card's element is #dir-card-sense
//     title: 'Senses',             the heading, always shown
//     order: 30,                   smaller comes first (sense 30, connect 40, radio 50)
//     open: false,                 unfolded at first; what the reader folded is kept while the page is open
//     summary: () => 'Off',        one line beside the heading while folded: text or a node, no request to the Echo in it.
//                                  Not read yet: '' (nothing shown)
//     render: (el) => { ... },     fills EL, an empty element, with rows (below)
//   });
//
// It returns { redraw() }: summary and content anew, for when something was read or saved.  render runs when the card is
// first unfolded and at each redraw(), not while it is folded.  A file that may run before direct.js:
//   (window.directCards = window.directCards || []).push({ ...the same }); then CARD.redraw() is there too.
//
// Reading and saving.  A card has its own path in web.c, answered only after signed_ok():
//   const s = (await echo.call('GET', '/api/sense')).json();      throws an Error with the Echo's own words ("error")
//   await echo.call('POST', '/api/sense', 'motion on');           text or bytes, signed
//   secrets are sealed, for unseal2 in web.c (seal2, "hassmic seal 2"), and never come back, only whether there is one:
//   await echo.call('POST', '/api/connect', (ctr) => `save ${hex(seal2(echo.k, ctr, enc.encode(JSON.stringify(o)), 'hassmic seal 2'))}`);
// Read once from outside render (when the file loads there is no login yet: echo is null), so from render or from
//   directReady(fn): fn runs whenever the AI page is opened, logged in.  Its place for the first GET, then redraw()
// `dir` is the last answer of GET /api/direct (null before the first).  Do not put settings into its POST "save": that writes
// direct.json whole from what direct.js knows, and would drop yours.  The ordinary settings (settings.c) are
// settingValue('name') and set('name', value), and settingRow(state.settings.find((s) => s.name === 'name')) is their row.
//
// Rows, as this page has them:
//   el.append(h('div', { class: 'row info' },
//     h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Name'), h('div', { class: 'row-val' }, 'Value'), h('p', { class: 'help' }, 'Words')),
//     h('div', { class: 'ctl btns' }, h('button', { onclick: f }, 'Change…'))));
// Beside them: dirForm(title, save) with dirField and dirInput (a dialog), ask({ title, ok, body, danger }) (yes or no),
// toast(text), errText(e), icon(name).  Text goes in as text (h does that): never html with something from outside.
//
// web/direct_*.js needs no other wiring: the Makefile embeds every such file there is, and index.html already loads
// direct_sense.js, direct_connect.js and direct_radio.js (one that is not there yet is a 404, nothing more).
const dirCards = [], dirOpen = new Map(), dirReadyFns = [];
function directCard(card) {
  card.redraw = () => { if (typeof dirCardPaint === 'function') dirCardPaint(card); };
  dirCards.push(card);
  dirCards.sort((a, b) => (a.order || 0) - (b.order || 0));
  dirPaint();
  return card;
}
function directReady(fn) { dirReadyFns.push(fn); if (dir && curPage === 'ai') fn(); }

// A folded part of the page: its heading and one line of how it stands
function dirFold(id, title, open, summary, fill) {
  if (!dirOpen.has(id)) dirOpen.set(id, !!open);
  const body = h('div', { class: 'dir-fold-body' }), line = h('span', { class: 'dir-fold-sum' });
  const el = h('details', { class: 'card dir-fold', id: `dir-card-${id}` }, h('summary', { id: `dir-fold-${id}` }, h('span', { class: 'dir-fold-t' }, title), line), body);
  let filled = false;
  const draw = () => {
    try { line.replaceChildren(...[summary()].filter((x) => x != null && x !== false)); } catch (e) { console.error(e); line.textContent = ''; }
    if (!el.open && !filled) return;
    filled = true;
    const box = h('div', {});
    try { fill(box); } catch (e) { console.error(e); box.append(h('p', { class: 'help' }, 'This part could not be shown.')); }
    body.replaceChildren(...box.childNodes);
  };
  el.open = dirOpen.get(id);
  el.ontoggle = () => { dirOpen.set(id, el.open); if (el.open && !filled) draw(); };
  el.redraw = draw;
  draw();
  return el;
}
// The cards of the other files are made once and stay: a redraw of the page does not take a field from under the hands
function dirCardPaint(card) {
  if (card.el) keepFocus(card.el, () => card.el.redraw());
}
// (dirCardBox, apart from what dirPaint draws anew)
const dirCardEls = () => dirCards.map((c) => c.el || (c.el = dirFold(c.id, c.title, c.open, () => c.summary ? c.summary() : '', (el) => c.render(el))));

const DIR_SERVICE = {
  anthropic: { name: 'Claude (Anthropic)', api: 'anthropic', url: '', keys: 'https://platform.claude.com/settings/keys', list: 'https://platform.claude.com/docs/en/about-claude/models/overview',
    models: ['claude-haiku-5-5', 'claude-sonnet-5-6', 'claude-opus-5-6'] },
  openai: { name: 'OpenAI', api: 'openai', url: '', keys: 'https://platform.openai.com/api-keys', list: 'https://platform.openai.com/docs/models', models: [] },
  gemini: { name: 'Gemini (Google)', api: 'openai', url: 'https://generativelanguage.googleapis.com/v1beta/openai', keys: 'https://aistudio.google.com/apikey', list: 'https://ai.google.dev/gemini-api/docs/models', models: [] },
  other: { name: 'Your own server, or another service', api: 'openai', url: null, models: [] },
};
const DIR_TROUBLE = {
  unreachable: 'Could not be reached', key: 'The key was not accepted', credit: 'No credit left, or a spending limit was reached',
  busy: 'Too many requests: try again in a minute', model: 'It does not know this model', down: 'It has trouble of its own right now',
  refused: 'It did not take the request', odd: 'Its answer was not understood', cut: 'Interrupted',
};

// The services one can talk with live (src/hassmic/live_<id>.c): what they use when nothing is chosen, and their voices
const DIR_LIVE = {
  gemini: { model: 'gemini-live-1', voices: ['Aoede', 'Charon', 'Fenrir', 'Kore', 'Leda', 'Orus', 'Puck', 'Zephyr'], list: 'https://ai.google.dev/gemini-api/docs/models' },
  openai: { model: 'gpt-realtime-2.1', voices: ['alloy', 'ash', 'ballad', 'cedar', 'coral', 'echo', 'marin', 'sage', 'shimmer', 'verse'], list: 'https://platform.openai.com/docs/models' },
};
const dirServiceOf = (r) => r.api === 'anthropic' && !r.url ? 'anthropic' : r.url && r.url.replace(/\/+$/, '') === DIR_SERVICE.gemini.url ? 'gemini' : !r.url && r.api !== 'anthropic' ? 'openai' : 'other';
const dirNames = (text) => text.split(',').map((x) => x.trim()).filter(Boolean);
const dirGoesTo = (e) => (e.url || (e.api === 'anthropic' ? 'https://api.anthropic.com/v1' : 'https://api.openai.com/v1')).replace(/\/+$/, '');

// The Echo's settings as a save sends them: every key stays where it is
function dirConfig(d) {
  const one = (e, keep, fields) => { const o = { keep }; for (const f of fields) if (e[f]) o[f] = e[f]; if (e.backup) o.backup = one(e.backup, `${keep}-backup`, fields); return o; };
  const o = { listen: one(d.listen, 'listen', ['url', 'model', 'language']), speak: one(d.speak, 'speak', ['url', 'model', 'voice']),
    routes: d.routes.map((r, i) => ({ ...one(r, String(i), ['title', 'api', 'url', 'model', 'effort']), names: [...r.names], ...(r.live ? { live: { ...r.live } } : {}) })) };
  for (const f of ['prompt', 'place']) if (d[f]) o[f] = d[f];
  o.zone = Intl.DateTimeFormat().resolvedOptions().timeZone || d.zone;       // the Echo has nobody else to ask
  if (d.ring) o.ring = { home: d.ring.home, cloud: d.ring.cloud };
  return o;
}
// the saved entry whose key goes to E's address already: a second model of the same service needs no key typed again
function dirKeyFor(d, e) {
  const to = dirGoesTo(e), all = [...d.routes.map((r, i) => [String(i), r]), ['listen', d.listen], ['speak', d.speak], ...['listen', 'speak'].filter((w) => d[w].backup).map((w) => [`${w}-backup`, d[w].backup])];
  const own = all.find(([k, x]) => k === e.keep && x.has_key && x.goes_to === to), any = own || all.find(([, x]) => x.has_key && x.goes_to === to);
  return any ? any[0] : '';
}

const dirTake = (r) => { dir = r.json(); dirAt = Date.now(); dirPaint(); };       // dirAt: what "in 40 s" in it counts from
async function dirPost(body) { dirTake(await echo.call('POST', '/api/direct', body)); }
async function dirSave(conf, done) {
  const b = enc.encode(JSON.stringify(conf));
  if (b.length > 8000) throw new Error('that is more than the Echo takes: shorten the instructions');
  await dirPost((ctr) => `save ${hex(seal2(echo.k, ctr, b, 'hassmic seal 2'))}`);
  toast(done);
}
async function dirRefresh() {
  if (echo && !document.hidden) try { dirTake(await echo.call('GET', '/api/direct')); } catch (e) { /* the next look */ }
  clearTimeout(dirPoll);
  // Overview: a timer set by voice shows within seconds
  if (dirShown()) dirPoll = setTimeout(dirRefresh, dir && dir.test && dir.test.busy ? 700 : curPage === 'overview' ? 5000 : 15000);
}
const dirShown = () => curPage === 'ai' || (!!(state && state.direct) && (curPage === 'overview' || curPage === 'wake'));
window.addEventListener('hashchange', () => setTimeout(() => { if (dirShown()) dirRefresh(); if (curPage === 'ai') for (const f of dirReadyFns) f(); }, 0));

async function dirTry(what) {
  try { dirSeen = 0; await dirPost(`test ${what}`); dirRefresh(); } catch (e) { toast(errText(e)); }
}
function dirResult(what) {
  const t = dir.test;
  if (!t || t.on !== what || t.seq === dirSeen) return null;
  if (t.busy) return h('p', { class: 'help dir-test' }, 'Trying…');
  const ok = t.what === 'none';
  return h('p', { class: 'help dir-test ' + (ok ? 'ok' : 'bad'), role: 'status' }, h('b', {}, ok ? `Works (${(t.ms / 1000).toFixed(1)} s)` : DIR_TROUBLE[t.what] || t.what), t.text ? `: ${t.text}` : '');
}

// ---------------------------------------------------------------- the forms

const dirInput = (id, value, more = {}) => h('input', { id, type: 'text', value: value || '', autocomplete: 'off', spellcheck: 'false', ...more });
const dirField = (id, label, el, ...help) => h('div', { class: 'field' }, h('label', { for: id }, label), el, help.filter(Boolean).map((x) => h('p', { class: 'help' }, x)));
const dirLink = (href, text) => h('a', { href, target: '_blank', rel: 'noreferrer noopener' }, text);
const dirKeyBad = (k) => k && !/^[\x21-\x7e]{1,390}$/.test(k) ? 'That is not a key: it has spaces or other characters no key has' : null;
const dirUrlBad = (u) => !/^https?:\/\/[^\s@?#]+$/.test(u) ? 'The address must start with https:// or http://' : null;

// remove: a button on the left that takes away what the form is about: { label, do }
function dirForm(title, save, remove) {
  const m = modal(title, 'mass'), msg = h('p', { class: 'help f-bad', role: 'alert' });
  const go = h('button', { class: 'primary', onclick: async () => {
    msg.textContent = ''; go.disabled = true;
    try { const bad = await save(); if (bad) msg.textContent = bad; else m.dlg.close(); }
    catch (e) { msg.textContent = errText(e).replace(/^Error: /, ''); }
    go.disabled = false;
  } }, 'Save');
  m.foot.append(...[remove ? h('button', { class: 'danger dir-remove', onclick: async () => { m.dlg.close(); await remove.do(); } }, remove.label) : null, h('button', { onclick: () => m.dlg.close() }, 'Cancel'), go].filter(Boolean));
  return { m, show: (...fields) => { m.body.append(...fields, h('div', { class: 'field' }, msg)); m.show(); } };
}

// An AI's live conversations, a part of its form.  service(): the one chosen there; called(): what one says to reach it
function dirLiveFields(was, service, called) {
  const l = was || { on: false }, tick = (id, on, text, ...help) => { const i = h('input', { type: 'checkbox', id, checked: !!on, onchange: () => paint() });
    return [i, h('div', { class: 'field' }, h('label', { for: id, class: 'dir-tick' }, i, ' ', text), h('p', { class: 'help' }, help))]; };
  const says = h('b', {}), [on, onField] = tick('dir-live', l.on, 'Talk live', 'A real conversation, back and forth, that you can interrupt. Say ', says, '. While it lasts, the Echo sends all it hears to this service, not just your question, and that costs more than questions do. The ring is lit all the time. “Stop”, the action button or 20 seconds of silence end it.');
  const [always, alwaysField] = tick('dir-live-always', l.always, 'Always', 'Every question to this AI starts a conversation. Otherwise only when you ask for one.');
  const voices = h('datalist', { id: 'dir-live-voices' }), voice = dirInput('dir-live-voice', l.voice, { list: 'dir-live-voices', placeholder: 'the usual one', maxlength: '60' });
  const model = dirInput('dir-live-model', l.model, { maxlength: '90' }), modelHelp = h('p', { class: 'help' });
  const words = (dir.wake || []).filter((w) => !w.on || w.live), taken = dir.routes.find((r) => r.live && r.live !== was && r.live.on && r.live.wake);
  const wake = h('select', { id: 'dir-live-wake', disabled: !!taken }, h('option', { value: '' }, 'None'), words.map((w) => h('option', { value: w.id }, w.name)));
  wake.value = l.wake || ''; if (wake.selectedIndex < 0) wake.value = '';
  const more = h('div', { class: 'dir-live-more' }, alwaysField,
    words.length ? dirField('dir-live-wake', 'A wake word of its own', wake, taken ? `${taken.title} has one, and only one AI can.` : 'This word leads straight into a conversation, faster than asking for one. Your usual wake word stays.') : null,
    h('div', { class: 'field' }, h('label', { for: 'dir-live-voice' }, 'Voice'), voice, voices), h('div', { class: 'field' }, h('label', { for: 'dir-live-model' }, 'Live model'), model, modelHelp));
  const box = h('div', { class: 'dir-live' }, onField, more);
  const paint = (changed) => {
    const s = DIR_LIVE[service()];
    box.classList.toggle('hidden', !s); more.classList.toggle('hidden', !on.checked);
    says.textContent = `“${homeWake()}, talk to ${called()}”`;
    if (!s) return;
    if (changed) voice.value = model.value = '';           // they were the other service's
    voices.replaceChildren(...s.voices.map((v) => h('option', { value: v }))); model.placeholder = s.model;
    modelHelp.replaceChildren('Empty: the usual one. Only a model made for live conversations works: ', dirLink(s.list, 'its models'), '.');
  };
  const value = () => {
    if (!DIR_LIVE[service()] || (!on.checked && !was)) return null;
    const o = { on: on.checked, service: service(), always: always.checked };
    for (const [k, el] of [['voice', voice], ['model', model], ['wake', wake]]) if (el.value.trim()) o[k] = el.value.trim();
    return o;
  };
  return { box, paint, value };
}

// One AI: a new one, or number I
function dirAiForm(i) {
  const r = i === undefined ? { title: '', api: 'anthropic', names: [], model: '' } : dir.routes[i];
  const service = h('select', { id: 'dir-service', onchange: () => paint(true) }, Object.entries(DIR_SERVICE).map(([k, s]) => h('option', { value: k }, s.name)));
  service.value = dirServiceOf(r);
  const title = dirInput('dir-title', r.title, { maxlength: '60' }), names = dirInput('dir-names', r.names.join(', '));
  const list = h('datalist', { id: 'dir-models' }), model = dirInput('dir-model', r.model, { list: 'dir-models' }), modelHelp = h('p', { class: 'help' });
  const url = dirInput('dir-url', r.url, { placeholder: 'http://192.168.1.20:11434/v1' });
  const key = dirInput('dir-key', '', { type: 'password' }), keyHelp = h('p', { class: 'help' });
  const effort = h('select', { id: 'dir-effort' }, [['', 'Usual'], ['low', 'Low (fastest)'], ['medium', 'Medium'], ['high', 'High (slowest)']].map(([v, t]) => h('option', { value: v }, t)));
  effort.value = r.effort || '';
  const urlField = dirField('dir-url', 'Address', url, 'Where its OpenAI-style API is, as Ollama, LM Studio, vLLM and many services have one: usually ending in /v1. Plain http:// only for a server in your own network.');
  const entryOf = () => {
    const s = DIR_SERVICE[service.value], e = { title: title.value.trim(), api: service.value === 'other' && dirServiceOf(r) === 'other' ? r.api : s.api, names: dirNames(names.value), model: model.value.trim() };
    const u = s.url === null ? url.value.trim() : s.url;
    if (u) e.url = u;
    if (effort.value) e.effort = effort.value;
    if (i !== undefined) e.keep = String(i);
    const l = live.value(); if (l) e.live = l;
    return e;
  };
  const live = dirLiveFields(r.live, () => service.value, () => dirNames(names.value)[0] || title.value.trim() || DIR_SERVICE[service.value].name.split(' ')[0]);
  names.oninput = title.oninput = () => live.paint();
  const paint = (changed) => {
    const s = DIR_SERVICE[service.value];
    live.paint(changed);
    urlField.classList.toggle('hidden', s.url !== null);
    list.replaceChildren(...s.models.map((x) => h('option', { value: x })));
    if (changed) model.value = s.models[0] || '';
    modelHelp.replaceChildren(...(s.list ? ['The name as the service writes it: ', dirLink(s.list, 'its models'), '.'] : ['The name as the server lists it.']));
    const has = dirKeyFor(dir, entryOf());
    key.placeholder = has ? 'Leave empty to use the key the Echo has' : '';
    keyHelp.replaceChildren(...(s.keys ? [dirLink(s.keys, 'Make a key'), '. It is sent sealed, never shown again, and goes to this service only.'] : ['If the server wants one. It goes to this address only.']));
  };
  url.oninput = () => paint(false);
  const f = dirForm(i === undefined ? 'Add an AI' : `Change ${r.title}`, async () => {
    const e = entryOf(), k = key.value.trim();
    if (!e.title) { title.focus(); return 'Give it a title.'; }
    if (!e.model) { model.focus(); return 'Which model?'; }
    if (service.value === 'other' && dirUrlBad(e.url || '')) { url.focus(); return dirUrlBad(e.url || ''); }
    if (dirKeyBad(k)) { key.focus(); return dirKeyBad(k); }
    const has = dirKeyFor(dir, e);
    if (!k && !has && service.value !== 'other') { key.focus(); return 'It needs a key.'; }
    delete e.keep;
    if (k) e.key = k; else if (has) e.keep = has;
    const c = dirConfig(dir);
    if (i === undefined) c.routes.push(e); else c.routes[i] = e;
    await dirSave(c, `${e.title} saved`);
    return null;
  }, i === undefined ? null : { label: 'Remove…', do: async () => { if (await ask({ title: `Remove ${r.title}?`, ok: 'Remove', danger: true, body: ['Its settings and its key go from the Echo.'] })) dirChange((c) => c.routes.splice(i, 1), `${r.title} removed`); } });
  paint(false);
  if (i === undefined) model.value = DIR_SERVICE.anthropic.models[0];
  f.show(dirField('dir-service', 'Service', service), urlField,
    dirField('dir-title', 'Title', title, 'What the Echo calls it when it says that it cannot reach it.'),
    dirField('dir-names', 'Names', names, 'What you say after the wake word to ask this one, such as "smart" or "my computer". Several with commas between them; none for the AI that answers when no name is said.'),
    h('div', { class: 'field' }, h('label', { for: 'dir-model' }, 'Model'), model, list, modelHelp),
    h('div', { class: 'field' }, h('label', { for: 'dir-key' }, 'Key'), key, keyHelp),
    dirField('dir-effort', 'Thinking', effort, 'How long it thinks before it answers. Usual: low for Claude, the model\'s own for the others. Not every model has this.'), live.box);
  title.focus();
}

// Speech to words ("listen") or words to speech ("speak")
function dirSpeechForm(what, second) {
  const s = (second ? dir[what].backup : dir[what]) || {}, hears = what === 'listen', slot = second ? `${what}-backup` : what;
  const key = dirInput('dir-key', '', { type: 'password' }), url = dirInput('dir-url', s.url, { placeholder: 'https://api.openai.com/v1' });
  const model = dirInput('dir-model', s.model, { placeholder: hears ? 'gpt-4o-mini-transcribe' : 'gpt-4o-mini-tts' });
  const extra = dirInput('dir-extra', hears ? s.language : s.voice, { placeholder: hears ? 'found out by itself' : 'alloy' });
  const entryOf = () => { const e = { keep: slot }; if (url.value.trim()) e.url = url.value.trim(); if (model.value.trim()) e.model = model.value.trim();
    if (extra.value.trim()) e[hears ? 'language' : 'voice'] = extra.value.trim(); return e; };
  const paint = () => { key.placeholder = dirKeyFor(dir, entryOf()) ? 'Leave empty to use the key the Echo has' : ''; };
  url.oninput = paint; paint();
  const f = dirForm((hears ? 'Listening' : 'Speaking') + (second ? ', backup service' : ''), async () => {
    const e = entryOf(), k = key.value.trim(), has = dirKeyFor(dir, e);
    if (e.url && dirUrlBad(e.url)) { url.focus(); return dirUrlBad(e.url); }
    if (dirKeyBad(k)) { key.focus(); return dirKeyBad(k); }
    if (!k && !has && !e.url) { key.focus(); return 'It needs a key.'; }
    delete e.keep;
    if (k) e.key = k; else if (has) e.keep = has;
    const c = dirConfig(dir);
    if (second) c[what].backup = e; else { if (c[what].backup) e.backup = c[what].backup; c[what] = e; }
    // OpenAI does both: its key, typed for one, is the other's too as long as that one has none
    const o = hears ? 'speak' : 'listen';
    if (!second && k && !dir[o].has_key && dirGoesTo(dir[o]) === dirGoesTo(e)) { delete c[o].keep; c[o].key = k; }
    await dirSave(c, 'Saved');
    return null;
  }, second && dir[what].backup ? { label: 'Remove', do: () => dirChange((c) => { delete c[what].backup; }, 'Removed') } : null);
  f.show(h('div', { class: 'field' }, h('label', { for: 'dir-key' }, 'Key'), key, h('p', { class: 'help' }, dirLink(DIR_SERVICE.openai.keys, 'Make a key at OpenAI'), '. It is sent sealed and never shown again.')),
    hears ? dirField('dir-extra', 'Language', extra, 'Two letters, such as en, fr or de: it understands better when it knows. Empty: any.')
      : dirField('dir-extra', 'Voice', extra, h('span', {}, 'By name: ', dirLink('https://platform.openai.com/docs/guides/text-to-speech', 'OpenAI\'s voices'), '.')),
    dirField('dir-model', 'Model', model),
    dirField('dir-url', 'Address', url, 'Empty: OpenAI. Any server with the same audio API works, also one of your own.'));
  key.focus();
}

// ---------------------------------------------------------------- the page

async function dirSwitch(on) {
  const yes = await ask(on ? { title: 'Answer directly?', ok: 'Switch', body: ['The Echo asks the AIs on this page by itself. It leaves Home Assistant: its entities there become unavailable, and automations cannot use it.', 'Its software starts again, which takes about half a minute.'] }
    : { title: 'Go back to Home Assistant?', ok: 'Switch', body: ['Home Assistant answers again, and the AIs on this page wait here until you switch back.', 'The Echo\'s software starts again, which takes about half a minute.'] });
  if (!yes) return;
  try { await dirPost(on ? 'connect direct' : 'connect ha'); toast('The Echo starts again: about half a minute'); } catch (e) { toast(errText(e)); }
}
async function dirChange(fn, done) {
  const c = dirConfig(dir); fn(c);
  try { await dirSave(c, done); } catch (e) { toast(errText(e)); }
}

const dirBtn = (k, text, onclick, more = {}) => h('button', { 'data-k': k, onclick, ...more }, text);
function dirLiveSays(r) {
  const w = r.live.wake && (dir.wake || []).find((x) => x.id === r.live.wake && x.live);
  return [r.live.always ? 'every question starts a conversation' : `“${homeWake()}, talk to ${r.names[0] || r.title}”`, w ? `or just “${w.name}”` : null].filter(Boolean).join(', ');
}
function dirAiRow(r, i) {
  const says = r.names.length ? r.names.map((n) => `“${n}”`).join(' or ') : null, own = dirServiceOf(r) === 'other';
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, r.title), i === 0 ? h('span', { class: 'badge acc' }, 'Default') : null),
      h('p', { class: 'help dir-says' }, i === 0 ? `Answers when you say no name${says ? `, or ${says}` : ''}` : says ? `Answers when you say ${says} first` : 'Has no name yet, so nothing reaches it: give it one with Change'),
      h('div', { class: 'row-val' }, h('span', { class: 'row-val-sub' }, `${r.model} · ${own ? r.goes_to : DIR_SERVICE[dirServiceOf(r)].name}`)),
      r.live && r.live.on ? h('div', { class: 'row-val' }, h('span', { class: 'badge' }, 'Live'), h('span', { class: 'row-val-sub' }, dirLiveSays(r))) : null, dirResult(String(i)), dirResult(`live-${i}`)),
    h('div', { class: 'ctl btns' }, i ? dirBtn(`first ${i}`, 'Make default', () => dirChange((c) => c.routes.unshift(...c.routes.splice(i, 1)), `${r.title} answers when no name is said`)) : null,
      dirBtn(`test ${i}`, 'Test', () => dirTry(String(i)), { 'aria-label': `Test ${r.title}` }), r.live && r.live.on ? dirBtn(`test live-${i}`, 'Test live', () => dirTry(`live-${i}`), { 'aria-label': `Test a live conversation with ${r.title}` }) : null, dirBtn(`change ${i}`, 'Change…', () => dirAiForm(i), { 'aria-label': `Change ${r.title}` })));
}
const dirPlaceOf = (s) => `${s.home ? 'At home' : 'In the cloud'} · ${s.url ? s.goes_to : 'OpenAI'}`;
const dirReady = (s) => s.has_key || s.url;
function dirSpeechRow(what, second) {
  const s = second ? dir[what].backup : dir[what], hears = what === 'listen', ready = s && dirReady(s), slot = second ? `${what}-backup` : what, name = hears ? 'Listening' : 'Speaking';
  const swap = () => dirChange((c) => { const b = c[what].backup; delete c[what].backup; c[what] = { ...b, backup: c[what] }; }, 'Swapped');
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, name),
      h('p', { class: 'help' }, second ? (ready ? 'Stands in by itself when the first one fails' : `None: when the first one fails, the Echo cannot ${hears ? 'understand you' : 'answer aloud'}`) : hears ? 'Turns what you say into words' : 'Reads the answers aloud'),
      ready ? h('div', { class: 'row-val' }, h('span', { class: 'row-val-sub' }, [dirPlaceOf(s), s.model || (hears ? 'gpt-4o-mini-transcribe' : 'gpt-4o-mini-tts'), hears ? s.language : s.voice || 'alloy'].filter(Boolean).join(' · ')))
        : second ? null : h('div', { class: 'row-val' }, h('span', { class: 'badge warn' }, 'Not set up'), h('span', { class: 'row-val-sub' }, 'needs a key')), dirResult(slot)),
    h('div', { class: 'ctl btns' }, second && ready ? dirBtn(`swap ${what}`, 'Use first', swap) : null, ready ? dirBtn(`test ${slot}`, 'Test', () => dirTry(slot), { 'aria-label': `Test ${name.toLowerCase()}` }) : null,
      dirBtn(`change ${slot}`, ready ? 'Change…' : second ? 'Add…' : 'Set up…', () => dirSpeechForm(what, second), { 'aria-label': `${ready ? 'Change' : 'Set up'} ${name.toLowerCase()}${second ? ', backup service' : ''}`, disabled: second && !dirReady(dir[what]) })));
}
// Which of the two the voice asked for ("use the cloud voice"), and the ring's colours for them
function dirWishRow() {
  const both = ['listen', 'speak'].some((w) => dir[w].backup && dir[w].backup.home !== dir[w].home);
  return both && h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Speech goes first to'), h('p', { class: 'help' }, 'Or say “use home speech” or “use cloud speech” after the wake word.')),
    h('div', { class: 'ctl' }, h('div', { class: 'seg', role: 'group', 'aria-label': 'Speech goes first to' }, [['', 'As set'], ['home', 'Home'], ['cloud', 'Cloud']].map(([v, t]) => h('button', { type: 'button', 'data-k': `wish ${v}`, class: dir.wish === v ? 'on' : '', 'aria-pressed': String(dir.wish === v),
      onclick: async () => { try { await dirPost(`speech ${v || 'saved'}`); } catch (e) { toast(errText(e)); } } }, t)))));
}
function dirRingRow() {
  const on = !!dir.ring, one = (k, label) => { const i = h('input', { type: 'color', id: `dir-ring-${k}`, value: dir.ring[k] || '#00a0ff' });
    i.onchange = () => dirChange((c) => { c.ring[k] = i.value; }, 'Saved'); return h('label', { for: i.id, class: 'help dir-colour' }, label, ' ', i); };
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Show where your speech goes'), h('p', { class: 'help' }, 'While the Echo thinks and speaks, its ring has one colour for home and one for the cloud.')),
    h('div', { class: 'ctl btns' }, on ? [one('home', 'Home'), one('cloud', 'Cloud')] : null,
      dirBtn('ring', on ? 'Usual ring' : 'Use colours', () => dirChange((c) => { if (on) delete c.ring; else c.ring = { home: '#00ff40', cloud: '#0050ff' }; }, 'Saved'))));
}
function dirPlaceForm() {
  const box = dirInput('dir-place', dir.place, { maxlength: '90', placeholder: 'Toronto, Canada' });
  const f = dirForm('Where the Echo is', async () => { const c = dirConfig(dir), v = box.value.trim(); if (v) c.place = v; else delete c.place; await dirSave(c, 'Saved'); return null; });
  f.show(dirField('dir-place', 'Town', box, 'For the weather, and told to the AIs with every question. The town goes to open-meteo.com when somebody asks for the weather. Empty: they ask you.'));
  box.focus();
}
async function dirPromptForm() {
  const box = h('textarea', { id: 'dir-prompt', rows: 9, maxlength: '3000', spellcheck: 'true' });
  box.value = dir.prompt || dir.usual_prompt;
  const f = dirForm('Instructions', async () => {
    const c = dirConfig(dir), v = box.value.replace(/\s+/g, ' ').trim();
    if (v && v !== dir.usual_prompt) c.prompt = v; else delete c.prompt;
    await dirSave(c, 'Instructions saved');
    return null;
  });
  f.show(dirField('dir-prompt', 'What every AI is told before your question', box, 'How to answer, your name, where you live. Empty: the usual ones.'));
}

const dirMode = () => {
  const ready = dir.routes.length && dirReady(dir.listen) && dirReady(dir.speak);
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, dir.direct ? 'Directly, with the AIs above' : 'Through Home Assistant'),
      h('p', { class: 'help' }, dir.direct ? 'Home Assistant is free software for smart homes that runs on a computer of yours. With it, the Echo becomes its voice, and the AIs here are not used.' : ready ? 'The AIs below are ready, but not used until you switch.' : 'To answer without Home Assistant: add an AI, set up listening and speaking, then switch.')),
    h('div', { class: 'ctl btns' }, dirBtn('mode', dir.direct ? 'Use Home Assistant…' : 'Answer directly…', () => dirSwitch(!dir.direct), { class: !dir.direct && ready ? 'primary' : '', disabled: !dir.direct && !ready })));
};
// What is seldom touched, folded, each with how it stands
const dirMore = () => [
  dirFold('backup', 'Backup speech services', false, () => { const b = ['listen', 'speak'].filter((w) => dir[w].backup); return b.length === 2 ? 'For listening and speaking' : b.length ? `Only for ${b[0]}ing` : 'None'; },
    (el) => el.append(dirSpeechRow('listen', true), dirSpeechRow('speak', true))),
  dirFold('ring', 'Ring colours', false, () => (dir.ring ? h('span', {}, h('i', { class: 'dir-dot', style: `background:${dir.ring.home || 'none'}` }), 'Home ', h('i', { class: 'dir-dot', style: `background:${dir.ring.cloud || 'none'}` }), 'Cloud') : 'The usual ring'), (el) => el.append(dirRingRow())),
  dirFold('prompt', 'Instructions for the AIs', false, () => (dir.prompt ? 'Your own' : 'The usual ones'), (el) => el.append(h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'What every AI is told before your question'), h('p', { class: 'help' }, dir.prompt || dir.usual_prompt)),
    h('div', { class: 'ctl btns' }, dirBtn('prompt', 'Change…', dirPromptForm))))),
  dir.direct ? dirFold('switch', 'Switch to Home Assistant', false, () => 'Not used now', (el) => el.append(dirMode())) : null,
].filter(Boolean);

function dirPaint() {
  directHomePaint(); directWakePaint();                    // direct_home.js
  if (!dirBox || !dir) return;
  // nothing new: nothing drawn anew, or a colour being picked would lose its box every 15 s
  const t = dir.trouble, sig = JSON.stringify([{ ...dir, timers: 0, trouble: t && { ...t, ago_s: dirAgo(t.ago_s) } }, dirSeen]);
  if (sig !== dirSig) {
    dirSig = sig;
    keepFocus(dirBox, () => dirBox.replaceChildren(...[
      t ? h('div', { class: 'callout' }, icon('warn'), h('p', {}, h('b', {}, `${homeWho(t.who)} ${(HOME_TROUBLE[t.what] || ['failed'])[0]}`), ` (${dirAgo(t.ago_s)}). ${(HOME_TROUBLE[t.what] || ['', ''])[1]}`, t.said ? h('span', { class: 'why' }, h('br', {}), `It said: ${t.said}`) : null)) : null,
      dir.direct ? null : titled('How the Echo answers', dirMode()),
      titled('Who answers', dir.routes.length ? dir.routes.map(dirAiRow) : h('div', { class: 'row info' }, h('p', { class: 'help' }, 'No AI yet. The first one you add answers when you say no name.')),
        h('div', { class: 'card-foot' }, dirBtn('add', 'Add an AI…', () => dirAiForm(), { class: dir.routes.length ? '' : 'primary' }))),
      titled('Hearing and speaking', ...[dirSpeechRow('listen'), dirSpeechRow('speak'), dirWishRow()].filter(Boolean)),
      titled('Your place', h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, dir.place || 'No town yet'),
        h('p', { class: 'help' }, `For the weather and the time. ${dir.zone ? `Time zone: ${dir.zone.replace(/_/g, ' ')}` : 'The time zone comes from this browser with the next change here'}`)),
        h('div', { class: 'ctl btns' }, dirBtn('place', dir.place ? 'Change…' : 'Set…', dirPlaceForm)))),
    ].filter(Boolean)));
    const kind = String(!!dir.direct);
    if (dirMoreBox.dataset.kind !== kind) { dirMoreBox.dataset.kind = kind; dirFolds = dirMore(); dirMoreBox.replaceChildren(...dirFolds); }
    else for (const f of dirFolds) keepFocus(f, () => f.redraw());
  }
  dirCardEls().forEach((e, i) => { if (dirCardBox.children[i] !== e) dirCardBox.insertBefore(e, dirCardBox.children[i] || null); });
}

function buildDirect(el) {
  dirBox = h('div', {}, h('p', { class: 'help' }, 'Reading…'));
  dirCardBox = h('div', {}); dirMoreBox = h('div', {}); dirSig = '';
  for (const c of dirCards) c.el = null;                   // logged in anew: nothing drawn before
  el.append(h('div', { id: 'direct' }, dirBox, dirCardBox, dirMoreBox));
  if (dir) dirPaint();
  dirRefresh();
  setTimeout(() => { if (curPage === 'ai') for (const f of dirReadyFns) f(); }, 0);
}
for (const c of window.directCards || []) directCard(c);
