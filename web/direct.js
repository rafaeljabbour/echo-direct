// Direct mode (proto_direct.c, docs/direct.md): which AIs the Echo talks to by itself and by which names, the services
// that turn speech into words and back, and whether the Echo answers this way or through Home Assistant.  Everything
// comes from GET /api/direct, which says of a key only whether there is one.  A change sends all of it (POST "save"),
// sealed, with the "rev" it began from: the Echo refuses (409) one that would undo what another page saved since.  A key belongs
// to a service (its address), or to one entry alone ("own": its label), and is sent only when it was typed.  The Echo tests what
// a save changed, and says of each service how it did last ("tried"), in a test or in a question.

let dir = null, dirLists = {}, dirNamesAsked = false, dirAt = 0, dirSig = '', dirBox = null, dirGroups = null, dirFolds = [], dirPoll = null;

// A card of another file on the AI page.  web/direct_*.js registers it, once, at its top level:
//
//   directCard({
//     id: 'sense',                 its own word, a-z and -: the card's element is #dir-card-sense
//     title: 'Senses',             the heading, always shown
//     group: 'does',               the part of the page it stands in (DIR_GROUPS); the last when that is not said
//     order: 30,                   smaller comes first in it (connect 10, radio 20, phone 30, sense 40)
//     open: false,                 unfolded at first; what the reader folded is kept while the page is open
//     summary: () => 'Off',        a few words beside the heading while folded: text or a node, no request to the Echo in it.
//                                  Not read yet: '' (nothing shown)
//     steady: false,               true: at a redraw the rows that are as they were stay.  Only when no handler in them holds on to `dir`
//     of: () => dir.x,             what of `dir` it shows, if it does: drawn anew when that is another
//     render: (el) => { ... },     fills EL, an empty element, with rows (below)
//   });
//
// It returns { redraw() }: summary and content anew, for when something was read or saved.  render runs when the card is
// first unfolded and at each redraw(), not while it is folded.  A file that may run before direct.js:
//   (window.directCards = window.directCards || []).push({ ...the same }); then CARD.redraw() is there too.
//
// Reading and saving.  A card has its own path, a row of `rows` in direct_page.c, answered only to who is logged in:
//   const senseNow = directReads('/api/sense', (s) => { sense = s; senseCard.redraw(); }, () => 15000);      GET when the AI page opens, and every 15 s (below)
//   await senseNow.post('motion on');      text or bytes, signed; throws an Error with the Echo's own words ("error")
//   secrets are sealed, for unseal2 in web.c (seal2, "hassmic seal 2"), and never come back, only whether there is one:
//   await phoneNow.post((ctr) => `save ${hex(seal2(echo.k, ctr, enc.encode(JSON.stringify(o)), 'hassmic seal 2'))}`);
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
// Beside them: dirForm(title, save, now) with dirField and dirInput (a dialog), ask({ title, ok, body, danger }) (yes or no),
// toast(text), errText(e), icon(name).  Text goes in as text (h does that): never html with something from outside.
//
// web/direct_*.js needs no other wiring: the Makefile embeds every such file there is, and index.html already loads
// direct_phone.js, direct_sense.js, direct_connect.js and direct_radio.js (one that is not there yet is a 404, nothing more).
const dirCards = [], dirOpen = new Map(), dirReadyFns = [];
function directCard(card) {
  card.redraw = () => { if (typeof dirCardPaint === 'function') dirCardPaint(card); };
  dirCards.push(card);
  dirCards.sort((a, b) => (a.order || 0) - (b.order || 0));
  dirPaint();
  return card;
}
function directReady(fn) { dirReadyFns.push(fn); if (dir && curPage === 'ai') fn(); }
// What a card reads from PATH: when the AI page opens, and again WAIT() ms after each answer while somebody looks at it.  TAKE gets every answer,
// also that of a post(), but none that a later request overtook
function directReads(path, take, wait) {
  let timer = null, asked = 0;
  const next = () => { clearTimeout(timer); if (curPage === 'ai') timer = setTimeout(() => (document.hidden ? next() : read()), wait()); };
  const read = async () => {
    const n = ++asked;
    try { const r = (await echo.call('GET', path)).json(); if (n === asked) take(r); } catch (e) { /* the next look */ }
    if (n === asked) next();
  };
  const post = async (body) => { const r = (await echo.call('POST', path, body)).json(); asked++; take(r); next(); };
  directReady(read);
  return { read, post };
}

// A folded part of the page: its heading and one line of how it stands
function dirFold(id, title, open, summary, fill, steady) {
  if (!dirOpen.has(id)) dirOpen.set(id, !!open);
  const body = h('div', { class: 'dir-fold-body' }), line = h('span', { class: 'dir-fold-sum' });
  const el = h('details', { class: 'dir-fold', id: `dir-card-${id}` }, h('summary', { id: `dir-fold-${id}` }, h('span', { class: 'dir-fold-t' }, title), line), body);
  let filled = false;
  const draw = () => {
    try { const now = summary(); el.classList.toggle('hidden', now === null); line.replaceChildren(now || ''); } catch (e) { console.error(e); line.textContent = ''; }
    if (!el.open && !filled) return;
    filled = true;
    const box = h('div', {});
    try { fill(box); } catch (e) { console.error(e); box.append(h('p', { class: 'help' }, 'This part could not be shown.')); }
    if (steady) swap(body, ...box.childNodes); else body.replaceChildren(...box.childNodes);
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
// (dirPaint puts them where they belong)
const dirCardEls = () => dirCards.map((c) => c.el || (c.el = dirFold(c.id, c.title, c.open, () => c.summary ? c.summary() : '', (el) => c.render(el), c.steady)));

// How a service did: in a word, what it did, what to do about it
const DIR_TROUBLE = {
  cert: ['Not trusted', 'shows a certificate that the Echo cannot check', 'Nothing was sent to it: something else could be answering in its place. Is it a server of your own? Then use its address at home, and press Test.'],
  unreachable: ['Not reached', 'could not be reached', 'It may be switched off, or the Echo is offline.'], key: ['Key refused', 'did not accept its key', 'Put in a new key with Change.'],
  credit: ['No credit', 'has no credit left, or reached its spending limit', 'Top up or raise the limit at the service.'], busy: ['Too busy', 'was too busy', 'Wait a minute and try again.'],
  model: ['Unknown model', 'does not know the model', 'Check the model\'s name with Change.'], down: ['Out of order', 'has trouble of its own', 'There is nothing to repair here: try again later.'],
  refused: ['Refused', 'did not take the request', ''], address: ['Wrong address', 'is not at this address', ''], clock: ['No time yet', 'could not be checked: the Echo does not know the time yet', 'It asks the internet for it. Try again in a minute.'], slow: ['Too slow', 'took too long to answer', 'Try again. A computer at home may need a smaller model.'], odd: ['Odd answer', 'gave an answer the Echo did not understand', 'Is it the right address and model?'], cut: ['Interrupted', 'was interrupted', ''], occupied: ['Not now', 'was not possible just then', ''],
  room: ['Too little room', 'has too little room', 'A question and its answer do not fit. On your own computer, give the model a longer context: 16,000 tokens or more. Elsewhere, set Thinking to Low with Change.'],
};
const dirDid = (what) => DIR_TROUBLE[what] || [what, 'failed', ''];

// What there is to know of each service is in the Echo's catalog.json, by id: dir.services.  Some things of it are said by its jobs
// ("think", "listen", "speak", "live"): each has what is suggested for it, { model, models, voice, voices }.  "other" is any that is not in it
const dirCalled = (id) => dir.services[id].name.split(' (')[0];
const dirFor = (...jobs) => Object.keys(dir.services).filter((id) => id !== 'other' && jobs.every((job) => dir.services[id][job]));
const dirFew = (...jobs) => dirFor(...jobs).filter((id) => !dir.services[id].more);       // those to begin with
const dirLive = (id) => (dir.services[id] || {}).live;
const dirNames = (text) => text.split(',').map((x) => x.trim()).filter(Boolean);
// Where a request goes, and which of the services with that JOB is there
const dirGoesTo = (e) => (e.url || (dir.services[e.api] || dir.services.openai).url).replace(/\/+$/, '');
const dirServiceOf = (e, job) => dirFor(job).find((id) => (dir.services[id].api || 'openai') === (e.api || 'openai') && dirGoesTo(dir.services[id]) === dirGoesTo(e)) || 'other';
// Its address as a save has it: one that its api has anyway is left out, so nothing counts as set up for that alone
const dirUrl = (id) => (id === dir.services[id].api ? '' : dir.services[id].url);
const dirAnd = (list) => list.join(', ').replace(/, (?=[^,]*$)/, ' and ');
const dirOr = (ids) => ids.map(dirCalled).join(' or ');
const dirOneKey = () => { const all = dirFew('think', 'listen', 'speak'); return `One ${dirOr(all)} key does all three: it hears you, thinks and speaks. With ${dirOr(dirFew('think').filter((id) => !all.includes(id)))} you also need a speech service.`; };
// What an entry is asked for JOB when nothing else is set
const dirSuggests = (job, e) => dir.services[dirServiceOf(e, job)][job] || {};
// The field to choose a service for JOB: a few, then the others, then any server
function dirPickService(job, onchange) {
  const few = dirFew(job), more = dirFor(job).filter((id) => !few.includes(id)), option = (id) => h('option', { value: id }, dir.services[id].name);
  return h('select', { id: 'dir-service', onchange }, few.map(option), more.length > 0 && h('optgroup', { label: 'More services' }, more.map(option)), option('other'));
}

// An entry as a save sends it: how it did last and what the Echo found out itself are not in it
function dirEntry(e) {
  const o = {}; for (const f of ['title', 'api', 'url', 'model', 'effort', 'language', 'voice', 'own']) if (e[f]) o[f] = e[f];
  if (e.names) o.names = [...e.names]; if (e.live) o.live = { ...e.live }; if (e.voices) o.voices = { ...e.voices }; if (e.backup) o.backup = dirEntry(e.backup);
  return o;
}
// Where the AI R is in D, which may be newer than R: as it was, or changed but with its title.  -1: it is gone
const dirWhere = (d, r) => { const was = JSON.stringify(dirEntry(r)), i = d.routes.findIndex((x) => JSON.stringify(dirEntry(x)) === was); return i >= 0 ? i : d.routes.findIndex((x) => x.title === r.title); };
// The Echo's settings as a save sends them, without the keys: it has those
function dirConfig(d) {
  const o = { rev: d.rev, listen: dirEntry(d.listen), speak: dirEntry(d.speak), routes: d.routes.map(dirEntry) };
  for (const f of ['prompt', 'place']) if (d[f]) o[f] = d[f];
  o.zone = Intl.DateTimeFormat().resolvedOptions().timeZone || d.zone;       // the Echo has nobody else to ask
  if (!d.language) o.browser = navigator.language;        // nor for what the household speaks: the Echo keeps it once (direct_save.c household), and Hearing and speaking shows it
  if (d.ring) o.ring = { home: d.ring.home, cloud: d.ring.cloud };
  return o;
}
const dirUses = () => [...dir.routes, ...['listen', 'speak'].flatMap((w) => [dir[w], dir[w].backup])].filter(Boolean);
const dirShare = (e, but) => dirUses().filter((x) => x !== but && x.has_key && !x.own && x.goes_to === dirGoesTo(e));     // what uses that address's key
const dirHasKey = (e) => typeof e.own === 'string' || dirShare(e).length > 0;
const dirReady = (s) => s.has_key || s.url;
const dirTrying = () => dirUses().some((x) => [x.tried, x.live_tried].some((t) => t && t.what === 'trying'));

const dirTake = (r) => { dir = r.json(); dirAt = Date.now(); dirPaint(); if (state && state.direct) { renderTop(); paintStatus('online_updates'); } homeOthers(); dirNext(); };       // dirAt: what "in 40 s" in it counts from
async function dirPost(body) { dirTake(await echo.call('POST', '/api/direct', body)); }
async function dirSave(conf, done) {
  const b = enc.encode(JSON.stringify(conf));
  if (b.length > 8000) throw new Error('that is more than the Echo takes: shorten the instructions');
  await dirPost((ctr) => `save ${hex(seal2(echo.k, ctr, b, 'hassmic seal 2'))}`);
  toast(done);
}
const DIR_OLD = 'These settings were changed on another page meanwhile, so nothing was saved.';
// Read again and again while a page shows it: soon after a test began, and a timer set by voice within seconds on Overview.
// A window nobody looks at asks only for the first answer
async function dirRefresh() {
  if (echo && (!dir || !document.hidden)) try { dirTake(await echo.call('GET', '/api/direct')); return; } catch (e) { console.error(e); }
  dirNext();
}
function dirNext() {
  clearTimeout(dirPoll);
  if (dirShown()) dirPoll = setTimeout(dirRefresh, !dir ? 2000 : dirTrying() || dir.update.busy ? 700 : curPage === 'ai' ? 15000 : 5000);
}
document.addEventListener('visibilitychange', () => { if (!document.hidden && dirShown()) dirRefresh(); });
const dirShown = () => curPage === 'ai' || (!!(state && state.direct) && ['overview', 'wake', 'system'].includes(curPage));
window.addEventListener('hashchange', () => setTimeout(() => { if (dirShown()) dirRefresh(); if (curPage === 'ai') for (const f of dirReadyFns) f(); }, 0));

async function dirTry(...what) { try { for (const w of what) await dirPost(`test ${w}`); } catch (e) { toast(errText(e)); } }
// How it did last: T is an entry's "tried"
function dirBadge(t) {
  const [cls, text] = !t ? ['', 'Not tried yet'] : t.what === 'trying' ? ['', 'Trying…'] : t.what === 'none' ? ['ok', t.ms >= 50 ? `Works · ${(t.ms / 1000).toFixed(1)} s` : 'Works'] : ['bad', dirDid(t.what)[0]];
  return h('span', { class: `badge ${cls}` }, t && t.what === 'trying' ? h('span', { class: 'spin' }) : null, text);
}
// For the row of WHO, named KEY: what is said when a test of it, or a question, ended otherwise than before (app.js keepFocus).  Not how long it took
function dirTells(key, who, ...tried) {
  const says = (t) => (!t ? 'Not tried yet' : t.what === 'trying' ? 'Trying' : t.what === 'none' ? 'Works' : [`${dirDid(t.what)[0]}. ${dirDid(t.what)[2]}`, t.said && `It said: ${t.said}`].filter(Boolean).join(' '));
  return { 'data-live': key, 'data-says': `${who}: ${tried.map(says).join('. Live: ')}` };
}
const dirDay = (d) => { const day = new Date(`${d}T12:00`); return day.toLocaleDateString('en-US', { month: 'long', day: 'numeric', ...(day.getFullYear() !== new Date().getFullYear() ? { year: 'numeric' } : {}) }); };
// What a service is asked for in the place of what is set (S), and until when it has that
function dirInstead(s, n = s.now) {
  const gone = [['model', n.model], ['voice', n.voice]].filter(([k, now]) => s[k] && s[k] !== now);
  return [gone.length ? `This service does not have ${gone.map(([k]) => `the ${k} “${s[k]}”`).join(' or ')}. The Echo uses ${gone.map(([k, now]) => (now ? `“${k === 'voice' ? dirVoiceName(s, now) : now}”` : `the usual ${k}`)).join(' and ')} instead, so there is nothing to do.` : null,
    n.ends ? `The service ends the model “${n.model}” on ${dirDay(n.ends)}. The Echo then takes another by itself.` : null].filter(Boolean).map((t) => h('p', { class: 'help' }, t));
}
// S's own model or voice (K) for a form, "" the usual one.  What the service does not have is not offered again, and what is suggested
// anyway stays open to the next suggestion
const dirChosen = (s, now, usual, k) => (s[k] && now[k] !== usual[k] ? now[k] : '');
const dirFailed = (t) => !!t && t.what !== 'none' && t.what !== 'trying';
// What to do about it.  URL: where it is
// Its certificate is in the way: until somebody has looked at it a test has nothing new to tell, so that button stands in place of Test
const dirUntrusted = (t) => !!t && t.what === 'cert';
function dirWhy(t, url) {
  return dirUntrusted(t) && certSays(url) || dirFailed(t) && h('p', { class: 'help' }, dirDid(t.what)[2], t.said ? h('span', { class: 'why' }, ` It said: ${t.said}`) : null);
}

// ---------------------------------------------------------------- the forms

const dirInput = (id, value, more = {}) => h('input', { id, type: 'text', value: value || '', autocomplete: 'off', spellcheck: 'false', ...more });
// (HELP: words, or a paragraph that is there already; read with the field)
function dirField(id, label, el, ...help) {
  const about = help.filter(Boolean).map((x) => (typeof x === 'string' ? h('p', { class: 'help' }, x) : x));
  dirAbout(el, id, about);
  return h('div', { class: 'field' }, h('label', { for: id }, label), el, about);
}
function dirAbout(el, id, about) { about.forEach((p, n) => { p.id = `${id}-help-${n}`; }); if (about.length) el.setAttribute('aria-describedby', about.map((p) => p.id).join(' ')); }
const dirLink = (href, text) => h('a', { href, target: '_blank', rel: 'noreferrer noopener' }, text);
const dirKeyBad = (k) => k && !/^[\x21-\x7e]{1,390}$/.test(k) ? 'That is not a key: it has spaces or other characters no key has' : null;
// A key typed for a service that has one already: for all that goes there, or for this entry alone (a second account).  WAS: the
// entry, FRESH: a new AI, KEY its field, entry(): as it is in the form now.  put(e): E with whose key it uses, or what is wrong
function dirOwn(was, fresh, key, entry, what) {
  const tick = h('input', { type: 'checkbox', id: 'dir-own', checked: !!was.own || fresh, onchange: () => paint() }), help = h('p', { class: 'help' });
  const box = h('div', { class: 'field' }, h('label', { for: 'dir-own', class: 'dir-tick' }, tick, ` This key is only for this ${what}`), help);
  const names = () => { const n = dirShare(entry(), was).map((x) => (x === dir.listen || x === dir.listen.backup ? 'listening' : x === dir.speak || x === dir.speak.backup ? 'speaking' : x.title)); return [...new Set(n)].join(', '); };
  const kept = (e) => was.own && was.goes_to === dirGoesTo(e);
  dirAbout(tick, 'dir-own', [help]);
  const paint = () => {
    const e = entry(), all = names();
    box.classList.toggle('hidden', !all || !(key.value || kept(e)));
    help.textContent = tick.checked ? `The key the Echo has stays for: ${all}.` : key.value ? `It takes the place of the key the Echo has, also for: ${all}.` : `It uses the same key as: ${all}.`;
    key.placeholder = kept(e) && (tick.checked || !all) ? 'Leave empty to keep its own key' : dirHasKey(e) ? 'Leave empty to use the key the Echo has' : '';
  };
  const put = (e) => { const mine = tick.checked && names(), k = key.value.trim(); if (k) { e.key = k; if (mine) e.own = true; } else if (kept(e) && (mine || !names())) e.own = was.own; return e; };
  key.oninput = paint;
  return { box, paint, put };
}
const dirUrlBad = (u) => !/^https?:\/\/[^\s@?#]+$/.test(u) ? 'The address must start with https:// or http://' : null;

// save(at) gives nothing when all is well, else what is wrong.  AT is what it changes: `dir` as it was when the form opened,
// not as it is now, which another page may have changed: then the Echo refuses, and what was typed goes onto the current
// settings once somebody asked for them.  now(at): what the form is about, undefined when it is gone.  remove: a button on
// the left that takes that away: { label, do }
function dirForm(title, save, now = () => null, remove = null) {
  let at = dir; const first = JSON.stringify(now(at));
  const m = modal(title, 'mass'), msg = h('p', { class: 'f-bad dir-msg hidden', id: 'dir-msg', role: 'alert' }), say = (t, bad = true) => { msg.replaceChildren(...[t].flat()); msg.classList.toggle('hidden', !t); msg.classList.toggle('f-bad', bad); msg.classList.toggle('wide', !bad || Array.isArray(t)); };
  const load = async () => {
    try { dirTake(await echo.call('GET', '/api/direct')); } catch (err) { say(errText(err)); return; }
    at = dir; const n = now(at);
    say(JSON.stringify(n) === first ? 'The current settings are loaded, and what you typed is still here. Save puts it into them.'
      : n === undefined ? 'This was removed on the other page. What you typed is still here: Save adds it again.' : ['This was changed on the other page too', typeof n === 'string' ? `. There it is now: “${n || 'nothing'}”` : '', '. What you typed is still here: Save puts it in its place.'], false);
    go.focus();
  };
  const go = h('button', { type: 'submit', class: 'primary', form: 'dir-form' }, 'Save'), form = h('form', { id: 'dir-form', novalidate: true }), busy = (on) => { go.busy = on; go.setAttribute('aria-disabled', String(on)); };       // (one that is disabled loses the keyboard)
  const typed = () => [...form.elements].map((e) => (e.type === 'checkbox' ? e.checked : e.value)).join('\n'); let was = '';
  form.onsubmit = async (e) => {
    e.preventDefault(); if (go.busy) return;
    say(''); busy(true);
    try { const bad = await save(at); if (bad) say(bad); else m.dlg.close(); }
    catch (err) { say(err.status === 409 ? [`${DIR_OLD} What you typed is still here. `, h('button', { type: 'button', class: 'dir-load', onclick: load }, 'Load the current settings')] : errText(err).replace(/^Error: /, '').replace(/^./, (c) => c.toUpperCase())); }
    busy(false);
  };
  m.dlg.oncancel = async (e) => {                            // Esc
    if (e.target !== m.dlg || typed() === was) return;
    e.preventDefault();
    if (await ask({ title: 'Close without saving?', ok: 'Close', body: ['What you typed is not saved yet.'] })) m.dlg.close();
  };
  m.body.append(form);
  m.foot.append(...[msg, remove ? h('button', { class: 'danger dir-remove', onclick: async () => { m.dlg.close(); await remove.do(); } }, remove.label) : null, h('button', { onclick: () => m.dlg.close() }, 'Cancel'), go].filter(Boolean));
  return { m, show: (...fields) => { form.append(...fields.flat().filter(Boolean)); m.show(); was = typed(); } };
}
// What the Echo answers to BODY under NAME, sealed for this browser: opened under the counter of this request and the answer's nonce
async function dirSecret(body, name) {
  const res = await echo.call('POST', '/api/direct', body), j = res.json()[name];
  return new TextDecoder().decode(seal2(echo.k, res.ctr, unhex(j.sealed), 'hassmic seal back 3', unhex(j.nonce)));
}
// Texts to be copied, TEXTS: [label or null, text].  (A page over plain HTTP has no navigator.clipboard)
function dirCopy(title, texts, ...intro) {
  const m = modal(title, 'copy');
  const pick = (box) => { box.focus(); getSelection().selectAllChildren(box); };
  m.body.append(...intro.map((x) => h('p', {}, x)), ...texts.map(([label, text]) => {
    const box = h('pre', { class: 'dir-copy', tabindex: '0', role: 'textbox', 'aria-readonly': 'true', 'aria-multiline': 'true', 'aria-label': label || title, onfocus: () => pick(box) }, text);
    return h('div', { class: 'field' }, label ? h('b', {}, label) : null, h('div', { class: 'dir-copy-row' }, box, h('button', { class: 'small', 'aria-label': `Copy: ${label || title}`, onclick: () => { pick(box); toast(document.execCommand('copy') ? 'Copied' : 'Press Ctrl+C to copy it'); } }, 'Copy')));
  }));
  m.foot.append(h('button', { class: 'primary', onclick: () => m.dlg.close() }, 'Done'));
  m.show(); m.body.querySelector('pre').focus();
  return m;
}
// What is wrong, and to the field it is about, which may be in a folded part
function dirBad(el, text) {
  const d = el.closest('details'), about = el.getAttribute('aria-describedby'); if (d) d.open = true;
  if (!el.hasAttribute('aria-invalid')) {
    el.setAttribute('aria-invalid', 'true'); el.setAttribute('aria-describedby', ['dir-msg', about].filter(Boolean).join(' '));
    el.addEventListener('input', () => { el.removeAttribute('aria-invalid'); if (about) el.setAttribute('aria-describedby', about); else el.removeAttribute('aria-describedby'); }, { once: true });
  }
  el.focus(); return text;
}

// What the services list themselves (GET /api/direct-models), asked for when a form opens and until the Echo has read them all.  A
// service whose key is not saved yet has no list
async function dirRead(dlg, paint) {
  for (let i = 0; i < 20; i++) {
    try { dirLists = (await echo.call('GET', '/api/direct-models')).json(); } catch (e) { console.error(e); return; }
    if (!dlg.open) return;
    paint();
    if (!Object.values(dirLists).some((l) => l.reading)) return;
    await new Promise((f) => setTimeout(f, 700));
  }
}
const dirListOf = (e) => dirLists[dirGoesTo(e)] || { models: [] };
// The voices to offer: ours, then what else the service lists.  A service whose voices are its own to name has none here ([])
function dirVoices({ voice, voices = voice ? [voice] : [] }, list = []) {
  const has = new Map(list.map((v) => [v.id, v]));
  return { first: voices.filter((id) => !has.size || has.has(id)).map((id) => has.get(id) || { id }), near: list.filter((v) => !voices.includes(v.id)) };
}
// (asked for once, when the page shows a voice whose name only its service can tell)
function dirVoicesNamed() {
  if (dirNamesAsked || curPage !== 'ai' || ![dir.speak, dir.speak.backup].some((s) => s && dirReady(s) && (dirSuggests('speak', s).voices || [0]).length === 0)) return;
  dirNamesAsked = true; dirRead({ get open() { return curPage === 'ai'; } }, dirPaint);
}
const dirVoiceName = (s, id) => ((dirListOf(s).voices || []).find((v) => v.id === id) || {}).title || id;
// Which models to offer for JOB ("think", "live", "listen", "speak"): first OURS, as far as the service has them, then near: what else it
// has for that, the newest first.  rest: found only by typing.  Few services say what a model is for, fewer still which hear or speak, and OpenAI has over a hundred
// for everything: of a long list, near are those called as one of ours but for the version ("gpt-7-luna" where ours is "gpt-6-luna")
const DIR_FEW = 12;
const dirKind = (id) => id.split(/[-_/:. ]+/).filter((w) => w && !/^\d/.test(w)).sort().join(' ');
function dirOffers(job, ours, models) {
  const has = new Map(models.map((m) => [m.id, m])), first = ours.filter((id) => !has.size || has.has(id)).map((id) => has.get(id) || { id });
  const copy = (id) => { const m = /^(.+)-\d{4}-?\d\d-?\d\d$/.exec(id); return m && has.has(m[1]); };       // the same model again, by its date
  const speech = ['listen', 'speak'], silent = speech.includes(job) && !models.some((m) => m.does && speech.some((w) => m.does.includes(w)));       // it does not say which are for speech
  const fit = models.filter((m) => !ours.includes(m.id) && !copy(m.id) && (!m.does || silent || m.does.includes(job)))
    .sort((a, b) => (b.created || 0) - (a.created || 0) || b.id.localeCompare(a.id, 'en', { numeric: true }));
  const kinds = new Set(ours.map(dirKind)), near = fit.length <= DIR_FEW ? fit : fit.filter((m) => kinds.has(dirKind(m.id)));
  return { first, near, rest: models.filter((m) => !first.includes(m) && !near.includes(m)) };
}
// A field for a name: a list to pick from, and any other by typing, which finds the REST too.  fill: usual, what is taken when nothing is
// picked ("" the service's own choice; undefined: something has to be), first, near and rest as dirOffers has them, at: whose they are
function dirPick(id, label, what, ...help) {
  const pick = h('select', { id, onchange: () => { want = pick.value; show(); if (want === '*') { typed.value = ''; typed.focus(); } } });
  const all = h('datalist', { id: `${id}-rest` }), typed = dirInput(`${id}-typed`, '', { list: `${id}-rest`, maxlength: '90', 'aria-label': `The ${what}'s name`, oninput: () => { want = '*'; } });
  const name = h('label', { for: id }, label), el = h('div', { class: 'field dir-pick' }, name, pick, typed, all, help);
  for (const x of [pick, typed]) dirAbout(x, id, help.filter(Boolean));
  let want = '', now = '', bare = true;
  const says = (m) => `${m.title || m.id}${m.ends ? ` (ends ${dirDay(m.ends)})` : ''}`, option = (m) => h('option', { value: m.id }, says(m));
  const show = () => { pick.classList.toggle('hidden', bare); typed.classList.toggle('hidden', !bare && want !== '*'); name.htmlFor = bare ? typed.id : id; };
  const value = () => (bare || want === '*' ? typed.value.trim() : want);
  const fill = ({ usual, first = [], near = [], rest = [], at }) => {
    const v = value(), offers = [...first, ...near].filter((m) => m.id !== usual), was = want === '*';
    bare = usual === undefined && !offers.length;
    const all_ = [...first, ...near, ...rest], known = all_.find((m) => m.id === v), mine = all_.find((m) => m.id === usual), group = (t, list) => list.length > 0 && h('optgroup', { label: t }, list.map(option));
    const next = [usual !== undefined && h('option', { value: '' }, mine ? `${says(mine)}, the usual one` : 'The usual one'),
      usual === undefined && !v && !was && h('option', { value: '' }, 'Choose…'), v && !was && v !== usual && !offers.some((m) => m.id === v) && option(known || { id: v }),
      ...(near.length ? [group('Suggested', first.filter((m) => m.id !== usual))] : first.filter((m) => m.id !== usual).map(option)), group(at ? `More from ${at}` : 'On this server', near.filter((m) => m.id !== usual)), h('option', { value: '*' }, `Another ${what}…`)].filter(Boolean);
    const sig = next.map((x) => x.outerHTML).join('');
    if (sig !== now) { now = sig; pick.replaceChildren(...next); }
    all.replaceChildren(...(bare ? near : rest).map((m) => h('option', { value: m.id }, m.title || '')));
    typed.placeholder = rest.length ? `Type to search ${rest.length} more` : `The ${what}'s name`;
    if (bare) typed.value = v; else if (!was) want = v === usual ? '' : v;
    pick.value = want; show();
  };
  const set = (v) => { want = v; typed.value = bare ? v : ''; };
  return { el, value, fill, set, at: () => (bare || want === '*' ? typed : pick) };
}

// An AI's live conversations, a part of its form.  service(): the one chosen there; called(): what one says to reach it
function dirLiveFields(was, now, service, called) {
  const l = was || { on: false }, tick = (id, on, text, ...help) => { const i = h('input', { type: 'checkbox', id, checked: !!on, onchange: () => paint() });
    const about = h('p', { class: 'help' }, help); dirAbout(i, id, [about]);
    return [i, h('div', { class: 'field' }, h('label', { for: id, class: 'dir-tick' }, i, ' ', text), about)]; };
  const says = h('b', {}), to = h('span', {}), [on, onField] = tick('dir-live', l.on, 'Talk live', 'While a live conversation is open, the room’s sound streams to ', to, '.');
  const [always, alwaysField] = tick('dir-live-always', l.always, 'Always', 'Every question to this AI starts a conversation. Otherwise only when you ask for one.');
  const voice = dirPick('dir-live-voice', 'Live voice', 'voice'), model = dirPick('dir-live-model', 'Live model', 'model', h('p', { class: 'help' }, 'Only a model made for live conversations works.'));
  if (was) for (const [k, f] of [['voice', voice], ['model', model]]) f.set(dirChosen(l, now, dirLive(l.service) || {}, k));
  const words = (dir.wake || []).filter((w) => !w.on || w.live), taken = dir.routes.find((r) => r.live && r.live !== was && r.live.on && r.live.wake);
  const wake = h('select', { id: 'dir-live-wake', disabled: !!taken }, h('option', { value: '' }, 'None'), words.map((w) => h('option', { value: w.id }, w.name)));
  wake.value = l.wake || ''; if (wake.selectedIndex < 0) wake.value = '';
  const more = h('div', { class: 'dir-live-more' }, h('p', { class: 'help dir-live-how' }, 'Say ', says, ' to start, or the same in your own words and language. “Stop”, the action button or 20 seconds of silence end it. It costs more than single questions do.'), alwaysField,
    words.length ? dirField('dir-live-wake', 'A wake word of its own', wake, taken ? `${taken.title} has one, and only one AI can.` : 'This word leads straight into a conversation, faster than asking for one. Your usual wake word stays.') : null,
    voice.el, model.el);
  const box = h('div', { class: 'dir-live' }, onField, more);
  const paint = (changed) => {
    const s = dirLive(service());
    box.classList.toggle('hidden', !s); more.classList.toggle('hidden', !on.checked);
    says.textContent = `“${homeWake()}, talk to ${called()}”`;
    if (!s) return;
    const id = service(), at = to.textContent = dirCalled(id), list = dirListOf(dir.services[id]), { model: usual, models = [usual], voice: usualVoice = '' } = s;
    if (changed) { voice.set(''); model.set(''); }         // they were the other service's
    voice.fill({ usual: usualVoice, ...dirVoices(s), at }); model.fill({ usual, ...dirOffers('live', models, list.models), at });
  };
  const value = () => {
    if (!dirLive(service()) || (!on.checked && !was)) return null;
    const o = { on: on.checked, service: service(), always: always.checked };
    for (const [k, v] of [['voice', voice.value()], ['model', model.value()], ['wake', wake.value]]) if (v) o[k] = v;
    return o;
  };
  return { box, paint, value };
}

// One AI: a new one, or number I.  A new one needs a key and nothing else: the rest has what is usual for its service
function dirAiForm(i) {
  const fresh = i === undefined, r = fresh ? { title: '', api: 'openai', names: [], model: '' } : dir.routes[i], alone = fresh ? !dir.routes.length : i === 0, began = dir;
  const service = dirPickService('think', () => paint(true)), was = dirServiceOf(r, 'think'), picked = () => dir.services[service.value], other = () => service.value === 'other';
  service.value = was;
  const title = dirInput('dir-title', r.title, { maxlength: '60' }), names = dirInput('dir-names', r.names.join(', '));
  const modelHelp = h('p', { class: 'help' }), model = dirPick('dir-model', 'Model', 'model', modelHelp); model.set(r.now ? r.now.model : r.model);
  const url = dirInput('dir-url', r.url, { placeholder: 'http://192.168.1.20:11434/v1' });
  const key = dirInput('dir-key', '', { type: 'password' }), keyHelp = h('p', { class: 'help' }), own = dirOwn(r, fresh, key, () => entryOf(), 'AI');
  const first = h('input', { type: 'checkbox', id: 'dir-first' }), effort = h('select', { id: 'dir-effort' }, [['', 'Usual'], ['low', 'Low (fastest)'], ['medium', 'Medium'], ['high', 'High (slowest)']].map(([v, t]) => h('option', { value: v }, t)));
  effort.value = r.effort || '';
  const urlField = dirField('dir-url', 'Address', url, 'Where its OpenAI-style API is, usually ending in /v1. Plain http:// only for a server in your own network.', dir.services.other.note);
  const entryOf = () => {
    const e = { title: title.value.trim(), api: other() && was === 'other' ? r.api : picked().api, names: dirNames(names.value), model: model.value() };
    const u = other() ? url.value.trim() : dirUrl(service.value);
    if (u) e.url = u;
    if (effort.value) e.effort = effort.value;
    const l = live.value(), own = Object.fromEntries(speaks.map((s, n) => [s.goes_to, voices[n].value()]).filter(([, v]) => v));
    if (l) e.live = l; if (Object.keys(own).length) e.voices = own;
    return e;
  };
  const speaks = [dir.speak, dir.speak.backup].filter((s) => s && dirReady(s)), voices = speaks.map((s, n) => {
    const f = dirPick(`dir-voice-${n}`, n ? 'Voice, when the backup service speaks' : 'Voice', 'voice', n ? null : h('p', { class: 'help' }, 'What this AI sounds like. The usual one is set under Speaking.'));
    f.set((r.voices || {})[s.goes_to] || ''); return f;
  });
  const live = dirLiveFields(r.live, r.live_now, () => service.value, () => dirNames(names.value)[0] || title.value.trim() || picked().name.split(' ')[0]);
  names.oninput = title.oninput = () => live.paint();
  // What the service before suggested makes way for this one's; what somebody typed stays
  const taken = dir.routes.flatMap((x) => x.names.map((n) => n.toLowerCase())); let had = { title: '', names: '' };
  const suggest = (s) => {
    const now = { title: s.title || '', names: alone ? '' : dirNames(s.names || '').filter((n) => !taken.includes(n)).join(', ') };
    for (const [k, el] of [['title', title], ['names', names]]) if (el.value === had[k]) el.value = now[k];
    had = now; model.set((s.think || {}).model || '');
  };
  const paint = (changed) => {
    const s = picked(), { model: usual, models = usual ? [usual] : [] } = s.think || {};
    if (changed) suggest(s);
    live.paint(changed);
    speaks.forEach((s, n) => voices[n].fill({ usual: s.now.voice, ...dirVoices(dirSuggests('speak', s), dirListOf(s).voices) }));
    urlField.classList.toggle('hidden', !other());
    model.fill({ ...dirOffers('think', models, dirListOf({ api: s.api, url: other() ? url.value.trim() : s.url }).models), at: other() ? '' : dirCalled(service.value) });
    modelHelp.replaceChildren(...(s.list ? ['Not sure? Keep the one that is there. ', dirLink(s.list, 'What they can do and cost'), '.'] : ['The name as the server lists it.']));
    key.setAttribute('aria-label', other() ? 'Key' : `Key for ${s.name}`); own.paint(); if (other() && !url.value.trim()) key.placeholder = '';
    keyHelp.replaceChildren(...(s.keys ? [dirLink(s.keys, 'Make a key'), '. It is sent sealed, never shown again, and goes to this service only.', s.note ? ` ${s.note}` : ''] : ['If the server wants one. It goes to this address only.']));
    if (!model.value()) more.open = true;
  };
  url.oninput = () => paint(false);
  const namesField = dirField('dir-names', 'Names', names, 'What you say after the wake word to ask this one, such as "smart" or "my computer". Several with commas between them.');
  const more = h('details', { class: 'more dir-form-more', open: !fresh }, h('summary', {}, alone ? 'Model, names and more' : 'Model and more'),
    model.el, voices.map((f) => f.el),
    dirField('dir-title', 'Title', title, 'What the Echo calls it when it says that it cannot reach it.'), alone ? namesField : null,
    dirField('dir-effort', 'Thinking', effort, 'How long it thinks before it answers. Usual: what suits the service. A model without this is asked without it.'), live.box);
  const f = dirForm(fresh ? 'Add an AI' : `Change ${r.title}`, async (at) => {
    const e = own.put(entryOf()), k = key.value.trim();
    if (other() && dirUrlBad(e.url || '')) return dirBad(url, dirUrlBad(e.url || ''));
    if (dirKeyBad(k)) return dirBad(key, dirKeyBad(k));
    if (!k && !dirHasKey(e) && !other()) return dirBad(key, 'It needs a key.');
    if (!e.model) return dirBad(model.at(), 'Which model?');
    if (!e.title) return dirBad(title, 'Give it a title.');
    const c = dirConfig(at), n = fresh ? -1 : dirWhere(at, r);
    if (n >= 0) c.routes.splice(n, 1);
    c.routes.splice(first.checked ? 0 : n < 0 ? c.routes.length : n, 0, e);
    // its key hears and speaks too, where nothing else does yet
    if (!other() && !e.own) for (const w of ['listen', 'speak']) if (picked()[w] && e.url && !dirReady(at[w])) c[w] = { ...c[w], url: e.url };
    await dirSave(c, `${e.title} saved`);
    if (fresh && !at.routes.length) searchFirst();
    return null;
  }, (at) => { const x = !fresh && at.routes[dirWhere(at, r)]; return fresh ? null : x && dirEntry(x); }, fresh ? null : { label: 'Remove…', do: async () => { if (await ask({ title: `Remove ${r.title}?`, ok: 'Remove', danger: true, body: ['Its settings go from the Echo, and its key too unless something else here uses it.'] })) dirChange((c) => c.routes.splice(i, 1), `${r.title} removed`, began); } });
  paint(fresh);
  f.show(dirField('dir-service', 'Service', service, fresh && !(dirReady(dir.listen) && dirReady(dir.speak)) ? dirOneKey() : null), urlField,
    dirField('dir-key', 'Key', key, keyHelp), own.box, alone ? null : [namesField, h('div', { class: 'field' }, h('label', { for: 'dir-first', class: 'dir-tick' }, first, ' Answers when you say no name'))], more);
  (fresh || dirFailed(r.tried) ? key : service).focus();
  dirRead(f.m.dlg, () => paint(false));
}

// What else a key for the service S is good for
function dirJobs(s) {
  const does = [['listen', 'listening'], ['think', 'thinking'], ['speak', 'speaking']].filter(([job]) => s[job]).map(([, word]) => word);
  return does.length > 1 ? `The same key does ${dirAnd(does)}.` : '';
}

// Speech to words ("listen") or words to speech ("speak")
function dirSpeechForm(what, second) {
  const s = (second ? dir[what].backup : dir[what]) || {}, hears = what === 'listen', began = dir;
  const service = dirPickService(what, () => { model.set(''); voice.set(''); paint(); });
  // for a new one: a service whose key the Echo has, and for a second one another than the first
  const free = dirFor(what).filter((id) => !second || id !== dirServiceOf(dir[what], what));
  service.value = dirReady(s) ? dirServiceOf(s, what) : free.find((id) => dirHasKey(dir.services[id])) || free[0];
  const key = dirInput('dir-key', '', { type: 'password' }), keyHelp = h('p', { class: 'help' }), url = dirInput('dir-url', service.value === 'other' ? s.url : '', { placeholder: 'http://192.168.1.20:8000/v1' });
  const set = (k) => dirChosen(s, s.now, dirSuggests(what, s), k);
  const model = dirPick('dir-model', 'Model', 'model'), voice = dirPick('dir-extra', 'Voice', 'voice'), language = dirInput('dir-extra', s.language, { placeholder: 'found out by itself' });
  model.set(set('model')); voice.set(set('voice'));
  const urlField = dirField('dir-url', 'Address', url, 'Any server with OpenAI\'s older audio API, also one of your own.');
  const entryOf = () => { const e = {}, u = service.value === 'other' ? url.value.trim() : dirUrl(service.value); if (u) e.url = u; if (model.value()) e.model = model.value();
    const x = hears ? language.value.trim() : voice.value(); if (x) e[hears ? 'language' : 'voice'] = x; return e; };
  const own = dirOwn(s, false, key, entryOf, 'service');
  const paint = () => {
    const e = entryOf(), other = service.value === 'other', to = dir.services[service.value], usual = to[what], list = other && !e.url ? { models: [] } : dirListOf(e), at = other ? '' : dirCalled(service.value);
    urlField.classList.toggle('hidden', !other); key.setAttribute('aria-label', other ? 'Key' : `Key for ${to.name}`);
    keyHelp.replaceChildren(...(other ? ['If the server wants one. It goes to this address only.'] : [dirLink(to.keys, 'Make a key'), '. It is sent sealed and never shown again. ', dirJobs(to), to.note ? ` ${to.note}` : '']));
    own.paint(); model.fill({ usual: usual.model, ...dirOffers(what, usual.models || [usual.model], list.models), at });
    voice.fill({ usual: usual.voice || '', ...dirVoices(usual, list.voices), at });
  };
  url.oninput = paint; paint();
  const f = dirForm((hears ? 'Listening' : 'Speaking') + (second ? ', backup service' : ''), async (at) => {
    const e = own.put(entryOf()), k = key.value.trim();
    if (service.value === 'other' && dirUrlBad(e.url || '')) return dirBad(url, dirUrlBad(e.url || ''));
    if (dirKeyBad(k)) return dirBad(key, dirKeyBad(k));
    if (!k && !dirHasKey(e) && service.value !== 'other') return dirBad(key, 'It needs a key.');
    const c = dirConfig(at);
    if (second) c[what].backup = e; else { if (c[what].backup) e.backup = c[what].backup; c[what] = e; }
    await dirSave(c, 'Saved');
    return null;
  }, (at) => { const x = second ? at[what].backup : at[what]; return x ? { ...dirEntry(x), backup: 0 } : null; }, second && dir[what].backup ? { label: 'Remove', do: () => dirChange((c) => { delete c[what].backup; }, 'Removed', began) } : null);
  f.show(dirField('dir-service', 'Service', service), urlField, dirField('dir-key', 'Key', key, keyHelp), own.box,
    hears ? dirField('dir-extra', 'Language', language, 'Two letters, such as en, fr or de: it understands better when it knows, and hears nothing else. Empty: any.') : voice.el, model.el);
  key.focus();
  dirRead(f.m.dlg, paint);
}

// ---------------------------------------------------------------- the page

async function dirSwitch(on) {
  const yes = await ask(on ? { title: 'Answer directly?', ok: 'Switch', body: ['The Echo asks the AIs on this page by itself. It leaves Home Assistant: its entities there become unavailable, and automations cannot use it.', 'Its software starts again, which takes about half a minute.'] }
    : { title: 'Go back to Home Assistant?', ok: 'Switch', body: ['Home Assistant answers again, and the AIs on this page wait here until you switch back.', 'The Echo\'s software starts again, which takes about half a minute.'] });
  if (!yes) return;
  try { await dirPost(on ? 'connect direct' : 'connect ha'); toast('The Echo starts again: about half a minute'); } catch (e) { toast(errText(e)); }
}
// A change without a form.  AT: the settings as they were where somebody pressed the button
async function dirChange(fn, done, at = dir) {
  const c = dirConfig(at); fn(c);
  try { await dirSave(c, done); } catch (e) { dirSorry(e); }
}
function dirSorry(e) { if (e.status === 409) dirRefresh(); toast(e.status === 409 ? `${DIR_OLD} Here are the current ones: do it again if you still want to.` : errText(e)); }

const dirBtn = (k, text, onclick, more = {}) => h('button', { 'data-k': k, onclick, ...more }, text);
function dirLiveSays(r) {
  const w = r.live.wake && (dir.wake || []).find((x) => x.id === r.live.wake && x.live);
  return [r.live.always ? 'every question starts a conversation' : `“${homeWake()}, talk to ${r.names[0] || r.title}”`, w ? `or just “${w.name}”` : null].filter(Boolean).join(', ');
}
function dirAiRow(r, i) {
  const live = r.live && r.live.on, says = r.names.length ? r.names.map((n) => `“${n}”`).join(' or ') : null, at = dirServiceOf(r, 'think'), voice = (r.voices || {})[dir.speak.goes_to];
  return h('div', { class: 'row info', ...dirTells(`ai ${r.title}`, r.title, r.tried, ...(live ? [r.live_tried] : [])) },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, r.title), dirBadge(r.tried)),
      h('p', { class: 'help dir-says' }, i === 0 ? `Answers when you say no name${says ? `, or ${says}` : ''}` : says ? `Answers when you say ${says} first` : 'Has no name yet, so nothing reaches it: give it one with Change'),
      h('div', { class: 'row-val' }, h('span', { class: 'row-val-sub' }, `${r.now.model} · ${at === 'other' ? r.goes_to : dir.services[at].name}${r.own ? ' · its own key' : ''}${voice ? ` · voice ${dirVoiceName(dir.speak, voice)}` : ''}`)), voice && (dir.voices_gone || []).some(([at, v]) => at === dir.speak.goes_to && v === voice) ? h('p', { class: 'help' }, `The speaking service does not have the voice “${dirVoiceName(dir.speak, voice)}”, so ${r.title} speaks with the usual one. Pick another with Change.`) : null, dirInstead(r), dirWhy(r.tried, r.goes_to),
      live ? h('div', { class: 'row-val' }, h('span', { class: 'badge' }, 'Live'), dirBadge(r.live_tried), h('span', { class: 'row-val-sub' }, dirLiveSays(r))) : null, live ? [dirInstead(r.live, r.live_now), dirWhy(r.live_tried, r.goes_to)] : null),
    h('div', { class: 'ctl btns' }, [r.tried, live && r.live_tried].some(dirUntrusted) && certBtn(`test ${i}`, r.goes_to) || dirBtn(`test ${i}`, 'Test', () => dirTry(String(i), ...(live ? [`live-${i}`] : [])), { 'aria-label': `Test ${r.title}` }),
      dirBtn(`change ${i}`, 'Change…', () => dirAiForm(i), { 'aria-label': `Change ${r.title}` })));
}
// What the Echo says without an AI, and in which language: English is there, any other the user's AI translates once.  Which one is the
// household's (dir.language: the first browser's, kept by the Echo), else what own.language found; changed here.  The choice: that one, what this
// browser speaks, English, and any other by its code
const dirTongue = (l) => l.split('-')[0].toLowerCase();
function dirTongueName(l) { const code = dirTongue(l); try { return new Intl.DisplayNames(['en'], { type: 'language' }).of(code) || code; } catch { return code; } }
function dirOwnSays() {
  const o = dir.own, name = dirTongueName(o.language || 'en'), what = 'For what the Echo says by itself: timers, reminders and when something is wrong.';
  return !o.language ? what : { ready: `${what} Your AI translated them.`, preparing: `${what} Your AI is translating them into ${name}: until then in English.`,
    failed: `${what} Not all could be translated into ${name} yet: the rest stays in English. The Echo tries again by itself.` }[o.state];
}
function dirOwnRow() {
  if (!dir.direct || !dir.routes.length || !dir.own) return null;
  const at = dir, now = dir.own.language || 'en', all = [now, ...(navigator.languages || []), 'en'].filter((l, i, a) => a.findIndex((x) => dirTongue(x) === dirTongue(l)) === i);
  const pick = h('select', { id: 'dir-own-language', 'data-k': 'language', 'aria-label': 'Your language' }, all.map((l) => h('option', { value: l, selected: l === now }, dirTongueName(l))), h('option', { value: '' }, 'Another…'));
  const set = (l) => dirChange((c) => { c.language = l; }, 'Saved', at);
  pick.onchange = async () => {
    if (pick.value) return set(pick.value);
    const l = await ask({ title: 'Another language', ok: 'Save', input: { label: 'Its code', max: 19 }, body: ['Two letters, such as de, fr or es. With a country where that matters: pt-BR.'], check: (v) => (/^[a-z]{2,3}(-[a-z0-9]+)*$/i.test(v) ? null : 'Two letters, such as de.') });
    if (l) set(l); else pick.value = now;
  };
  return h('div', { class: 'row info', id: 'dir-card-language', 'data-live': 'own language', 'data-says': dirOwnSays() },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Your language'), h('p', { class: 'help' }, dirOwnSays())),
    h('div', { class: 'ctl' }, pick));
}
const dirPlaceOf = (s, job) => { const at = dirServiceOf(s, job); return `${s.home ? 'At home' : 'In the cloud'} · ${at === 'other' ? s.goes_to : dirCalled(at)}`; };
function dirSpeechRow(what, second) {
  const s = second ? dir[what].backup : dir[what], hears = what === 'listen', ready = s && dirReady(s), slot = second ? `${what}-backup` : what, name = hears ? 'Listening' : 'Speaking', called = `${name.toLowerCase()}${second ? ', backup service' : ''}`;
  const at = dir, swap = () => dirChange((c) => { const b = c[what].backup; delete c[what].backup; c[what] = { ...b, backup: c[what] }; }, 'Swapped', at);
  return h('div', { class: 'row info', ...(ready ? dirTells(slot, `${name}${second ? ', backup service' : ''}`, s.tried) : {}) },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, name), ready ? dirBadge(s.tried) : second ? null : h('span', { class: 'badge warn' }, 'Not set up')),
      h('p', { class: 'help' }, second ? (ready ? 'Stands in by itself when the first one fails' : `None: when the first one fails, the Echo cannot ${hears ? 'understand you' : 'answer aloud'}`) : hears ? 'Turns what you say into words' : 'Reads the answers aloud'),
      ready ? h('div', { class: 'row-val' }, h('span', { class: 'row-val-sub' }, [dirPlaceOf(s, what), s.now.model, hears ? s.language : s.now.voice && dirVoiceName(s, s.now.voice), s.own && 'its own key'].filter(Boolean).join(' · '))) : null, ready ? dirInstead(s) : null, ready ? dirWhy(s.tried, s.goes_to) : null),
    h('div', { class: 'ctl btns' }, second && ready ? dirBtn(`swap ${what}`, 'Use first', swap, { 'aria-label': `Use first for ${name.toLowerCase()}: this backup service` }) : null, ready ? dirUntrusted(s.tried) && certBtn(`test ${slot}`, s.goes_to) || dirBtn(`test ${slot}`, 'Test', () => dirTry(slot), { 'aria-label': `Test ${called}` }) : null,
      dirBtn(`change ${slot}`, ready ? 'Change…' : second ? 'Add…' : 'Set up…', () => dirSpeechForm(what, second), { 'aria-label': `${ready ? 'Change' : second ? 'Add' : 'Set up'} ${called}`, disabled: second && !dirReady(dir[what]) })));
}
// How fast the voice, podcasts and books are heard (direct_speed.c).  The steps are the Echo's; by voice it may be between two of them
let dirSpeedSoon = 0;
function dirSpeedRow() {
  const at = dir, near = at.speeds.reduce((a, v, i) => (Math.abs(v - at.speed) < Math.abs(at.speeds[a] - at.speed) ? i : a), 0), last = at.speeds.length - 1;
  const r = h('input', { type: 'range', id: 'dir-speed', 'data-k': 'speed', min: 0, max: last, step: 1, value: near, 'aria-label': 'Speaking speed' }), out = h('output', { 'aria-live': 'off' });
  const paint = (v) => { out.textContent = v === 100 ? 'Normal' : `${v / 100}×`; r.setAttribute('aria-valuetext', out.textContent); r.style.setProperty('--p', `${r.value / last * 100}%`); };
  r.oninput = () => paint(at.speeds[r.value]);
  const save = async () => { try { await dirPost(`speed ${at.speeds[r.value]}`); } catch (e) { toast(errText(e)); r.value = near; paint(at.speed); } };
  r.onchange = () => { clearTimeout(dirSpeedSoon); dirSpeedSoon = setTimeout(save, 300); };          // (an arrow key held down is one change, not ten)
  paint(at.speed);
  return h('div', { class: 'row val' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Speaking speed'), h('p', { class: 'help' }, 'For the voice, podcasts and audiobooks. Or say “speak slower”.')),
    h('div', { class: 'ctl' }, h('div', { class: 'slider' }, r, out)));
}
// Which of the two the voice asked for ("use the cloud voice"), with the backup services it chooses between; and the ring's colors for them
function dirWishRow() {
  const both = ['listen', 'speak'].some((w) => dir[w].backup && dir[w].backup.home !== dir[w].home);
  return both && h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Speech goes first to'), h('p', { class: 'help' }, 'Or say “use home speech” or “use cloud speech” after the wake word.')),
    h('div', { class: 'ctl' }, h('div', { class: 'seg', role: 'group', 'aria-label': 'Speech goes first to' }, [['', 'As set'], ['home', 'Home'], ['cloud', 'Cloud']].map(([v, t]) => h('button', { type: 'button', 'data-k': `wish ${v}`, class: dir.wish === v ? 'on' : '', 'aria-pressed': String(dir.wish === v),
      onclick: async () => { try { await dirPost(`speech ${v || 'saved'}`); } catch (e) { toast(errText(e)); } } }, t)))));
}
function dirRingRow() {
  const at = dir, on = !!dir.ring, one = (k, label) => { const i = h('input', { type: 'color', id: `dir-ring-${k}`, value: dir.ring[k] || '#00a0ff' });
    i.onchange = () => dirChange((c) => { c.ring[k] = i.value; }, 'Saved', at); return h('label', { for: i.id, class: 'help dir-color' }, label, ' ', i); };
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Show where your speech goes'), h('p', { class: 'help' }, 'While the Echo thinks and speaks, its ring has one color for home and one for the cloud.')),
    h('div', { class: 'ctl btns' }, on ? [one('home', 'Home'), one('cloud', 'Cloud')] : null,
      dirBtn('ring', on ? 'Usual ring' : 'Use colors', () => dirChange((c) => { if (on) delete c.ring; else c.ring = { home: '#00ff40', cloud: '#0050ff' }; }, 'Saved', at))));
}
function dirPlaceForm() {
  const box = dirInput('dir-place', dir.place, { maxlength: '90', placeholder: 'Toronto, Canada' });
  const f = dirForm('Where the Echo is', async (at) => { const c = dirConfig(at), v = box.value.trim(); if (v) c.place = v; else delete c.place; await dirSave(c, 'Saved'); return null; }, (at) => at.place);
  f.show(dirField('dir-place', 'Town', box, 'For the weather, and told to the AIs with every question. The town goes to open-meteo.com when somebody asks for the weather. Empty: they ask you.'));
  box.focus();
}
async function dirPromptForm() {
  const box = h('textarea', { id: 'dir-prompt', rows: 5, maxlength: '3000', spellcheck: 'true' });
  box.value = dir.prompt || dir.usual_prompt;
  const f = dirForm('Instructions', async (at) => {
    const c = dirConfig(at), v = box.value.replace(/\s+/g, ' ').trim();
    if (v && v !== dir.usual_prompt) c.prompt = v; else delete c.prompt;
    await dirSave(c, 'Instructions saved');
    return null;
  }, (at) => at.prompt || at.usual_prompt);
  f.show(dirField('dir-prompt', 'How the AIs talk', box, 'Who they are, how long they answer, your name. The Echo itself tells them the time, the place and what they can do. Empty: the usual ones.'));
  box.focus();
}

// All of this page to the other Echos of the network, in place of what they have; the Echo sends it itself (direct_peers.c)
async function dirCopyAll() {
  if (!await ask({ title: `Copy to ${dirAnd(dir.echos)}?`, ok: 'Copy', body: ['What is on this page here replaces what is there: the AIs with their keys, listening and speaking, the connections, the town, the instructions and your phone. The calendars, the trusted certificates and what the AIs remember are added to theirs. A certificate that they trust for the same server is replaced.', 'It goes straight from Echo to Echo, sealed.'] })) return;
  try {
    const { copied_to: yes, not_copied_to: no } = await (await echo.call('POST', '/api/direct', 'copy')).json();
    toast([yes.length && `Copied to ${yes.join(', ')}`, ...no.map((x) => `${x.echo}: ${x.why}`)].filter(Boolean).join('. ') || 'There is no other Echo now');
  } catch (e) { toast(errText(e)); }
}

// A row with a switch: SET(on, the switch) saves it
function dirOnOff(id, label, on, about, set, ...more) {
  const s = h('input', { type: 'checkbox', id, role: 'switch', 'aria-label': label });
  s.checked = on; s.onchange = () => set(s.checked, s);
  const says = h('p', { class: 'help' }, about); helped(s, says);
  return h('div', { class: 'row info beside' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, label), says, ...more), h('div', { class: 'ctl' }, h('label', { class: 'switch' }, s, h('span'))));
}
// What the Echo remembers without being asked: a switch each
const dirMemory = (what, label, on, about, ...more) => dirOnOff(`mem-${what}`, label, on, about, async (want, s) => {
  if (what === 'past' && !want && dir.past.count && !await ask({ title: 'Switch it off?', ok: 'Switch off', danger: true, body: ['The past conversations on this Echo are deleted.'] })) { s.checked = true; return; }
  try { await dirPost(`${what} ${want ? 'on' : 'off'}`); } catch (e) { toast(errText(e)); dirRefresh(); }
}, ...more);
async function dirPastForget() {
  if (!await ask({ title: 'Forget all past conversations?', ok: 'Forget', danger: true, body: [`They are deleted from this Echo${dir.echos.length ? '; your other Echos keep theirs' : ''}. What the AIs were asked to remember stays.`] })) return;
  try { await dirPost('past forget'); toast('Forgotten'); } catch (e) { toast(errText(e)); }
}
async function dirForget(x) { try { await dirPost(`forget ${x.number}`); toast('Forgotten'); } catch (e) { toast(errText(e)); dirRefresh(); } }
function dirNoteForm() {
  const box = h('textarea', { id: 'dir-note', rows: 2, maxlength: '200', spellcheck: 'true' });
  dirForm('Remember', async () => {
    const v = box.value.replace(/\s+/g, ' ').trim(); if (!v) return dirBad(box, 'Say what');
    await dirPost(`remember ${v}`); toast('Remembered'); return null;
  }).show(dirField('dir-note', 'What should the AIs know?', box, 'A name, a taste, or what to do when you say something. It goes to every AI you ask, with each question.'));
  box.focus();
}

const dirMode = () => {
  const ready = dir.routes.length && dirReady(dir.listen) && dirReady(dir.speak);
  return h('div', { class: 'row info', id: 'dir-card-switch' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, dir.direct ? 'Switch to Home Assistant' : 'Through Home Assistant'),
      h('p', { class: 'help' }, dir.direct ? 'Home Assistant is free software for smart homes that runs on a computer of yours. With it, the Echo becomes its voice, and the AIs here are not used.' : ready ? 'The AIs below are ready, but not used until you switch.' : 'To answer without Home Assistant: add an AI below, then switch.')),
    h('div', { class: 'ctl btns' }, dirBtn('mode', dir.direct ? 'Use Home Assistant…' : 'Answer directly…', () => dirSwitch(!dir.direct), { class: !dir.direct && ready ? 'primary' : '', disabled: !dir.direct && !ready })));
};
const dirPlaceRow = () => h('div', { class: 'row info beside' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Your place'), h('div', { class: 'row-val' }, dir.place || 'No town yet'),
  h('p', { class: 'help' }, `For the weather and the time. ${dir.zone ? `Time zone: ${dir.zone.replace(/_/g, ' ')}` : 'The time zone comes from this browser with the next change here'}`)),
h('div', { class: 'ctl btns' }, dirBtn('place', dir.place ? 'Change…' : 'Set…', dirPlaceForm, { 'aria-label': dir.place ? 'Change the town' : 'Set the town' })));
const dirPromptRow = () => h('div', { class: 'row info beside', id: 'dir-card-prompt' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Instructions'), h('p', { class: 'help dir-prompt' }, dir.prompt || 'Who they are and how long they answer: the usual ones')),
  h('div', { class: 'ctl btns' }, dirBtn('prompt', 'Change…', dirPromptForm, { 'aria-label': 'Change the instructions' })));
// An Echo Show: what is said there can be read by all in the room, so the page says it, and where the switch is
const dirScreenRow = () => { const on = settingValue('screen_text'); return on === undefined ? null : h('div', { class: 'row info beside', id: 'dir-card-screen' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'On the screen'),
  h('p', { class: 'help' }, on ? 'Shows what you ask, the answer, the weather, lists and the calendar. Anybody in the room can read it.' : 'What you ask and the answer are not shown.')), h('div', { class: 'ctl btns' }, dirBtn('screen', 'Change…', () => { location.hash = '#/screen'; }, { 'aria-label': 'Change what the screen shows' }))); };
const dirCopyRow = () => h('div', { class: 'row info beside', id: 'dir-card-copy' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Your other Echos'), h('p', { class: 'help' }, `Copy all of this page to ${dirAnd(dir.echos)}, with the keys.`)),
  h('div', { class: 'ctl btns' }, dirBtn('copy', 'Copy…', dirCopyAll, { disabled: !dir.routes.length })));

// The parts of the page after "Who answers": the rows that are always there, then what is folded, by its group
const DIR_GROUPS = [
  { id: 'speech', title: 'Hearing and speaking', rows: () => [dirSpeechRow('listen'), dirSpeechRow('speak'), dirOwnRow(), dirSpeedRow()] },
  { id: 'knows', title: 'What the AIs know', rows: () => [dirPlaceRow(), dirPromptRow()] },
  { id: 'does', title: 'What the Echo can do', rows: () => [dirScreenRow()] },
  { id: 'beyond', title: 'Other Echos and programs', rows: () => [dir.echos.length ? dirCopyRow() : null, agentRow(), serveRow(), dir.direct ? dirMode() : null] },
];
const dirGroupOf = (id) => dirGroups.find((g) => g.id === id) || dirGroups[dirGroups.length - 1];
// What is long or seldom touched, folded, each with how it stands: [its group, the fold]
const dirMore = () => [
  ['speech', dirFold('backup', 'Backup speech services', false, () => { const b = ['listen', 'speak'].filter((w) => dir[w].backup); return (b.length === 2 ? 'For both' : b.length ? `Only for ${b[0]}ing` : 'None') + (dir.wish ? ` · ${dir.wish} first` : ''); },
    (el) => el.append(...[dirSpeechRow('listen', true), dirSpeechRow('speak', true), dirWishRow()].filter(Boolean)))],
  ['speech', dirFold('ring', 'Ring colors', false, () => (dir.ring ? h('span', {}, h('i', { class: 'dir-dot', style: `background:${dir.ring.home || 'none'}` }), 'Home ', h('i', { class: 'dir-dot', style: `background:${dir.ring.cloud || 'none'}` }), 'Cloud') : 'The usual ring'), (el) => el.append(dirRingRow()))],
  ['knows', dirFold('notes', 'What the AIs remember', false, () => (dir.notes.length ? `${dir.notes.length} ${dir.notes.length === 1 ? 'thing' : 'things'}` : 'Nothing yet'), (el) => el.append(
    ...dir.notes.map((x) => h('div', { class: 'row info beside' }, h('div', { class: 'row-t' }, h('div', { class: 'row-val' }, x.text), x.noticed ? h('p', { class: 'help' }, 'Noticed in a conversation') : null), h('div', { class: 'ctl btns' }, dirBtn(`forget ${x.number}`, 'Forget', () => dirForget(x), { 'aria-label': `Forget: ${x.text}` })))),
    h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('p', { class: 'help' }, `Say it: “${homeWake()}, remember that my sister is called Anna” or “when I say good morning, tell me the weather and play the news”. All AIs know it and are told it with every question${dir.echos.length ? ', on all your paired Echos' : ''}. Reminders and routines have a time: they are on the Overview.`)), h('div', { class: 'ctl btns' }, dirBtn('note', 'Add…', dirNoteForm))),
    dirMemory('learn', 'Notice things by itself', dir.learns, 'After a conversation, the AI you spoke with keeps lasting facts that you mentioned, such as names and tastes, and corrects what has changed. It is told to leave out health, money and passwords. It cannot tell a guest from you.'),
    dirMemory('past', 'Past conversations', dir.past.on, `Kept for 30 days on this Echo only${dir.past.count ? `, ${dir.past.count} ${dir.past.count === 1 ? 'question' : 'questions'} now` : ''}. An AI looks something up${dir.echos.length ? ', on your other Echos too,' : ''} when you come back to it: “what was that restaurant you told me about yesterday?” For a day it also knows what the Echo said by itself, such as a reminder: “what was that?”`,
      dir.past.count ? dirBtn('past-forget', 'Forget all…', dirPastForget, { class: 'link' }) : null)))],
  ['beyond', certFold()],
];

function dirPaint() {
  directHomePaint();                    // direct_home.js
  if (!dirBox || !dir) return;
  // nothing new: nothing drawn anew, or a color being picked would lose its box every 15 s
  const t = dir.trouble, sig = JSON.stringify([{ ...dir, timers: 0, trouble: t && { ...t, ago_s: dirAgo(t.ago_s) } }, Object.values(dirLists).map((l) => l.voices)]);
  dirVoicesNamed();
  if (sig !== dirSig) {
    dirSig = sig;
    keepFocus(dirBox, () => dirBox.replaceChildren(...[
      t ? h('div', { class: 'callout' }, icon('warn'), h('p', {}, h('b', {}, `${homeWho(t.who)} ${dirDid(t.what)[1]}`), ` (${dirAgo(t.ago_s)}). ${dirDid(t.what)[2]}`, t.said ? h('span', { class: 'why' }, h('br', {}), `It said: ${t.said}`) : null)) : null,
      dir.direct ? null : titled('How the Echo answers', dirMode()),
      titled('Who answers', dir.routes.length ? dir.routes.map(dirAiRow) : h('div', { class: 'row info' }, h('p', { class: 'help' }, `No AI yet. ${dirOneKey()}`)),
        h('div', { class: 'card-foot' }, dirBtn('add', 'Add an AI…', () => dirAiForm(), { class: dir.routes.length ? '' : 'primary' }))),
    ].filter(Boolean)));
    for (const g of dirGroups) keepFocus(g.box, () => g.box.replaceChildren(...g.rows().filter(Boolean)));
    for (const [, f] of dirFolds) keepFocus(f, () => f.redraw());
  }
  dirGroups[0].el.parentNode.classList.remove('hidden');
  if (!dirFolds.length) for (const [group, f] of dirFolds = dirMore()) dirGroupOf(group).el.append(f);
  dirCardEls().forEach((e, i) => { if (!e.parentNode) dirGroupOf(dirCards[i].group).el.append(e); });
  for (const c of dirCards) if (c.of) { const now = JSON.stringify(c.of()); if (now !== c.drawn) { c.drawn = now; c.redraw(); } }
}

function buildDirect(el) {
  dirBox = h('div', {}, titled('Who answers', h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…')))); dirFolds = []; dirSig = '';
  dirGroups = DIR_GROUPS.map((g) => { const box = h('div', { class: 'dir-rows' }); return { ...g, box, el: h('div', { class: 'card' }, h('div', { ...HEAD, class: 'sub-head' }, g.title), box) }; });
  for (const c of dirCards) c.el = null;                   // logged in anew: nothing drawn before
  el.append(h('div', { id: 'direct' }, dirBox, h('div', { class: 'dir-groups hidden' }, dirGroups.map((g) => g.el))));
  if (dir) dirPaint();
  dirRefresh();
  setTimeout(() => { if (curPage === 'ai') for (const f of dirReadyFns) f(); }, 0);
}
for (const c of window.directCards || []) directCard(c);
