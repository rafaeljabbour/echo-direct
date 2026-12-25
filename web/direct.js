// Direct mode (proto_direct.c, docs/direct.md): which AIs the Echo talks to by itself and by which names, the services
// that turn speech into words and back, and whether the Echo answers this way or through Home Assistant.  Everything
// comes from GET /api/direct, which says of a key only whether there is one.  A change sends all of it (POST "save"),
// sealed; a key that was not typed again is named by the entry that has it ("keep"), and the Echo refuses that for
// another address than the key was given for.

let dir = null, dirBox = null, dirPoll = null, dirSeen = 0;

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

const dirServiceOf = (r) => r.api === 'anthropic' && !r.url ? 'anthropic' : r.url && r.url.replace(/\/+$/, '') === DIR_SERVICE.gemini.url ? 'gemini' : !r.url && r.api !== 'anthropic' ? 'openai' : 'other';
const dirNames = (text) => text.split(',').map((x) => x.trim()).filter(Boolean);
const dirGoesTo = (e) => (e.url || (e.api === 'anthropic' ? 'https://api.anthropic.com/v1' : 'https://api.openai.com/v1')).replace(/\/+$/, '');

// The Echo's settings as a save sends them: every key stays where it is
function dirConfig(d) {
  const one = (e, keep, fields) => { const o = { keep }; for (const f of fields) if (e[f]) o[f] = e[f]; if (e.backup) o.backup = one(e.backup, `${keep}-backup`, fields); return o; };
  const o = { listen: one(d.listen, 'listen', ['url', 'model', 'language']), speak: one(d.speak, 'speak', ['url', 'model', 'voice']),
    routes: d.routes.map((r, i) => ({ ...one(r, String(i), ['title', 'api', 'url', 'model', 'effort']), names: [...r.names] })) };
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

async function dirPost(body) { dir = (await echo.call('POST', '/api/direct', body)).json(); dirPaint(); }
async function dirSave(conf, done) {
  const b = enc.encode(JSON.stringify(conf));
  if (b.length > 8000) throw new Error('that is more than the Echo takes: shorten the instructions');
  await dirPost((ctr) => `save ${hex(seal2(echo.k, ctr, b, 'hassmic seal 2'))}`);
  toast(done);
}
async function dirRefresh() {
  try { dir = (await echo.call('GET', '/api/direct')).json(); dirPaint(); } catch (e) { /* the next look */ }
  clearTimeout(dirPoll);
  if (curPage === 'ai') dirPoll = setTimeout(dirRefresh, dir && dir.test && dir.test.busy ? 700 : 15000);
}
window.addEventListener('hashchange', () => setTimeout(() => { if (curPage === 'ai') dirRefresh(); }, 0));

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

function dirForm(title, save) {
  const m = modal(title, 'mass'), msg = h('p', { class: 'help f-bad', role: 'alert' });
  const go = h('button', { class: 'primary', onclick: async () => {
    msg.textContent = ''; go.disabled = true;
    try { const bad = await save(); if (bad) msg.textContent = bad; else m.dlg.close(); }
    catch (e) { msg.textContent = errText(e).replace(/^Error: /, ''); }
    go.disabled = false;
  } }, 'Save');
  m.foot.append(h('button', { onclick: () => m.dlg.close() }, 'Cancel'), go);
  return { m, show: (...fields) => { m.body.append(...fields, h('div', { class: 'field' }, msg)); m.show(); } };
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
    return e;
  };
  const paint = (changed) => {
    const s = DIR_SERVICE[service.value];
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
  });
  paint(false);
  if (i === undefined) model.value = DIR_SERVICE.anthropic.models[0];
  f.show(dirField('dir-service', 'Service', service), urlField,
    dirField('dir-title', 'Title', title, 'What the Echo calls it when it says that it cannot reach it.'),
    dirField('dir-names', 'Names', names, 'What you say after the wake word to ask this one, such as "smart" or "my computer". Several with commas between them; none for the AI that answers when no name is said.'),
    h('div', { class: 'field' }, h('label', { for: 'dir-model' }, 'Model'), model, list, modelHelp),
    h('div', { class: 'field' }, h('label', { for: 'dir-key' }, 'Key'), key, keyHelp),
    dirField('dir-effort', 'Thinking', effort, 'How long it thinks before it answers. Usual: low for Claude, the model\'s own for the others. Not every model has this.'));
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
  const f = dirForm((hears ? 'Listening' : 'Speaking') + (second ? ', second service' : ''), async () => {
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
  });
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

function dirAiRow(r, i) {
  const says = r.names.length ? r.names.map((n) => `“${n}”`).join(', ') : null;
  const val = h('div', { class: 'row-val' }, r.model, h('span', { class: 'row-val-sub' }, DIR_SERVICE[dirServiceOf(r)].name === DIR_SERVICE.other.name ? r.goes_to : DIR_SERVICE[dirServiceOf(r)].name));
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, r.title), i === 0 ? h('span', { class: 'badge acc' }, 'Default') : null), val,
      h('p', { class: 'help' }, i === 0 ? `Answers when no name is said${says ? `, and to ${says}` : ''}` : says ? `Answers to ${says}` : 'Has no name yet, so nothing reaches it'), dirResult(String(i))),
    h('div', { class: 'ctl btns' }, h('button', { onclick: () => dirTry(String(i)) }, 'Test'), h('button', { onclick: () => dirAiForm(i) }, 'Change…'),
      i ? h('button', { onclick: () => dirChange((c) => c.routes.unshift(...c.routes.splice(i, 1)), `${r.title} answers when no name is said`) }, 'Make default') : null,
      h('button', { onclick: async () => { if (await ask({ title: `Remove ${r.title}?`, ok: 'Remove', danger: true, body: ['Its settings and its key go from the Echo.'] })) dirChange((c) => c.routes.splice(i, 1), `${r.title} removed`); } }, 'Remove')));
}
function dirSpeechRow(what) {
  const s = dir[what], hears = what === 'listen', ready = s.has_key || s.url;
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, hears ? 'Listening' : 'Speaking'),
      h('div', { class: 'row-val' }, ready ? s.model || (hears ? 'gpt-4o-mini-transcribe' : 'gpt-4o-mini-tts') : 'Not set up', h('span', { class: 'row-val-sub' }, ready ? [s.url ? s.goes_to : 'OpenAI', hears ? s.language : s.voice || 'alloy'].filter(Boolean).join(' · ') : 'needs a key')),
      h('p', { class: 'help' }, hears ? 'Turns what you say into words' : 'Reads the answers aloud'), dirResult(what)),
    h('div', { class: 'ctl btns' }, ready && !s.backup ? h('button', { onclick: () => dirSpeechForm(what, true) }, 'Add a second…') : null, ready ? h('button', { onclick: () => dirTry(what) }, 'Test') : null, h('button', { onclick: () => dirSpeechForm(what) }, ready ? 'Change…' : 'Set up…')));
}
function dirBackupRow(what) {
  const s = dir[what].backup, hears = what === 'listen';
  return s && h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, hears ? 'Listening, second service' : 'Speaking, second service'),
      h('div', { class: 'row-val' }, s.model || (hears ? 'gpt-4o-mini-transcribe' : 'gpt-4o-mini-tts'), h('span', { class: 'row-val-sub' }, [s.url ? s.goes_to : 'OpenAI', hears ? s.language : s.voice].filter(Boolean).join(' · '))),
      h('p', { class: 'help' }, 'Stands in by itself when the first one fails'), dirResult(`${what}-backup`)),
    h('div', { class: 'ctl btns' }, h('button', { onclick: () => dirTry(`${what}-backup`) }, 'Test'), h('button', { onclick: () => dirSpeechForm(what, true) }, 'Change…'),
      h('button', { onclick: () => dirChange((c) => { const b = c[what].backup; delete c[what].backup; c[what] = { ...b, backup: c[what] }; }, 'Swapped') }, 'Use first'),
      h('button', { onclick: () => dirChange((c) => { delete c[what].backup; }, 'Removed') }, 'Remove')));
}
// Which of the two the voice asked for ("use the cloud voice"), and the ring's colours for them
function dirWishRow() {
  const both = ['listen', 'speak'].some((w) => dir[w].backup && dir[w].backup.home !== dir[w].home);
  return both && h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Speech goes first to'), h('p', { class: 'help' }, 'Or say it: “Alexa, use home speech”, “Alexa, use cloud speech”.')),
    h('div', { class: 'ctl btns' }, [['', 'As listed'], ['home', 'Home'], ['cloud', 'Cloud']].map(([v, t]) => h('button', { class: dir.wish === v ? 'primary' : '', 'aria-pressed': String(dir.wish === v),
      onclick: async () => { try { await dirPost(`speech ${v || 'saved'}`); } catch (e) { toast(errText(e)); } } }, t))));
}
function dirRingRow() {
  const on = !!dir.ring, one = (k, label) => { const i = h('input', { type: 'color', id: `dir-ring-${k}`, value: dir.ring[k] || '#00a0ff' });
    i.onchange = () => dirChange((c) => { c.ring[k] = i.value; }, 'Saved'); return h('label', { for: i.id, class: 'help' }, label, ' ', i); };
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Ring colours'), h('p', { class: 'help' }, 'While it thinks and speaks, the ring shows where your speech goes.')),
    h('div', { class: 'ctl btns' }, on ? [one('home', 'Home'), one('cloud', 'Cloud')] : null,
      h('button', { onclick: () => dirChange((c) => { if (on) delete c.ring; else c.ring = { home: '#00ff40', cloud: '#0050ff' }; }, 'Saved') }, on ? 'Usual ring' : 'Use colours')));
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

function dirPaint() {
  if (!dirBox || !dir) return;
  const t = dir.trouble, ready = dir.routes.length && (dir.listen.has_key || dir.listen.url) && (dir.speak.has_key || dir.speak.url);
  const ago = t ? (t.ago_s < 90 ? 'just now' : t.ago_s < 5400 ? `${Math.round(t.ago_s / 60)} minutes ago` : `${Math.round(t.ago_s / 3600)} hours ago`) : '';
  keepFocus(dirBox, () => dirBox.replaceChildren(...[
    t ? h('div', { class: 'callout' }, icon('warn'), h('p', {}, h('b', {}, `${t.who}: ${DIR_TROUBLE[t.what] || t.what}`), ` (${ago})`, t.said ? h('span', { class: 'why' }, h('br', {}), t.said) : null)) : null,
    titled('How the Echo answers', h('div', { class: 'row info' },
      h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, dir.direct ? 'Directly, with the AIs below' : 'Through Home Assistant'),
        h('p', { class: 'help' }, dir.direct ? 'No Home Assistant and no computer needed.' : ready ? 'The AIs below are ready, but not used until you switch.' : 'To answer without Home Assistant, add an AI and set up listening and speaking, then switch.')),
      h('div', { class: 'ctl btns' }, h('button', { class: !dir.direct && ready ? 'primary' : '', disabled: !dir.direct && !ready ? '' : null, onclick: () => dirSwitch(!dir.direct) }, dir.direct ? 'Use Home Assistant…' : 'Answer directly…')))),
    titled('AIs', dir.routes.length ? dir.routes.map(dirAiRow) : h('div', { class: 'row info' }, h('p', { class: 'help' }, 'None yet. The first one you add answers when no name is said.')),
      h('div', { class: 'card-foot' }, h('button', { class: dir.routes.length ? '' : 'primary', onclick: () => dirAiForm() }, 'Add an AI…'))),
    titled('Speech', ...[dirSpeechRow('listen'), dirBackupRow('listen'), dirSpeechRow('speak'), dirBackupRow('speak'), dirWishRow(), dirRingRow()].filter(Boolean)),
    titled('Place and time', h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, dir.place || 'No town yet'),
      h('p', { class: 'help' }, dir.zone ? `Time zone ${dir.zone}, taken from the browser that saved here last` : 'The time zone is taken from this browser with the next change here')),
      h('div', { class: 'ctl btns' }, h('button', { onclick: dirPlaceForm }, 'Change…')))),
    titled('Instructions', h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, dir.prompt ? 'Your own' : 'The usual ones'), h('p', { class: 'help' }, dir.prompt || dir.usual_prompt)),
      h('div', { class: 'ctl btns' }, h('button', { onclick: dirPromptForm }, 'Change…')))),
  ].filter(Boolean)));
}

function buildDirect(el) {
  dirBox = h('div', { id: 'direct' }, h('p', { class: 'help' }, 'Reading…'));
  el.append(dirBox);
  if (dir) dirPaint();
  dirRefresh();
}
