// The AI page and Overview in direct mode (web/direct.js, web/direct_home.js), without a browser: what is said of the services as
// they did last, what a save sends, and that the first answer is asked for in a window nobody looks at.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const read = (n) => fs.readFileSync(path.join(__dirname, '../../web', n), 'utf8');
const OPENAI = 'https://api.openai.com/v1', HOME = 'http://192.168.1.20:8790/v1', GEMINI = 'https://generativelanguage.googleapis.com/v1beta/openai';
const values = {}, kept = {}, listeners = {}, calls = [], timers = []; let answer = null;
const ctx = vm.createContext({
  console, Intl, URL, crypto, btoa, Uint8Array, navigator: { language: 'de-AT', languages: ['de-AT', 'de', 'en-US', 'en'] }, setInterval: () => 0, clearTimeout: () => {}, setTimeout: (f, ms) => { timers.push(ms); return 0; },
  window: { addEventListener: () => {} }, document: { hidden: false, addEventListener: (n, f) => { listeners[n] = f; } },
  h: (tag, attrs, ...kids) => ({ tag, attrs, kids: kids.flat(Infinity), text: kids.flat(Infinity).filter((k) => k != null && k !== false).map((k) => (typeof k === 'object' ? k.text : String(k))).join('') }),
  titled: (title, ...rows) => ({ tag: 'div', attrs: {}, kids: rows.flat(Infinity), text: title }), HEAD: {}, helped: () => {}, settingValue: (n) => values[n], toast: () => {}, errText: String, icon: () => null, directHomePaint: () => {}, store: (k, v) => (v === undefined ? kept[k] : void (kept[k] = v)), renderTop: () => {}, paintStatus: () => {}, state: { direct: true, settings: [] }, curPage: 'overview',
  echo: { call: async (...a) => { calls.push(a); if (!answer) throw new Error('offline'); return { json: () => answer }; } },
});
vm.runInContext(`${read('direct.js')}\n${read('direct_cert.js')}\n${read('direct_home.js')}\n${read('direct_update.js')}\n${read('direct_lists.js')}\n${read('direct_phone.js')}\n${read('direct_connect.js')}\ndirectHomePaint = () => {};
  const have = (d) => { dir = d; }, look = (d) => { dir = d; const [cls, , title, text, act] = homeHow(); return { cls, title, text, act: act ? act.text : '' }; };`, ctx);
const run = (code) => vm.runInContext(code, ctx), look = (d) => { ctx.d = d; return run('look(d)'); };

const works = { what: 'none', ms: 0, said: '' }, is = (what) => ({ what, ms: 0, said: 'its words' });
const ai = (tried, more) => ({ title: 'ChatGPT', api: 'openai', model: 'm', now: { model: 'm' }, names: [], has_key: true, goes_to: OPENAI, tried, ...more });
const SERVICES = {
  openai: { name: 'OpenAI (ChatGPT)', title: 'ChatGPT', names: 'chatgpt', api: 'openai', url: OPENAI, keys: 'k', think: { model: 'thinks-1' }, listen: { model: 'hears-1' }, speak: { model: 'says-1', voice: 'one', voices: ['one', 'two'] } },
  anthropic: { name: 'Claude (Anthropic)', title: 'Claude', names: 'claude', api: 'anthropic', url: 'https://api.anthropic.com/v1', think: { model: 'thinks-3' } },
  gemini: { name: 'Gemini (Google)', title: 'Gemini', names: 'gemini', api: 'openai', url: GEMINI, free: true, think: { model: 'thinks-2' }, listen: { model: 'hears-2' }, speak: { model: 'says-2', voices: ['star'] } },
  voices: { name: 'Voices', url: 'https://voices.example/v1', more: true, listen: { model: 'hears-4' }, speak: { model: 'says-4', voice: 'x1', voices: [] } },
  many: { name: 'Many (of all)', title: 'Many', names: 'many', api: 'openai', url: 'https://many.example/v1', more: true, free: true, think: { model: 'thinks-5' } },
  other: { name: 'Your own', api: 'openai', listen: { model: 'hears-0' }, speak: { model: 'says-0', voice: 'zero' } } };
const part = (tried, more) => ({ has_key: true, goes_to: OPENAI, tried, ...more });
const all = (r, l, s, more) => ({ direct: true, routes: r ? [r] : [], listen: l, speak: s, trouble: null, services: SERVICES, echos: [], notes: [], calendars: [], update: { channel: 'off' }, learns: true, past: { on: true, count: 0 }, wake: [], zone: 'UTC', month: { questions: 0, unanswered: 0, failed: [], usual_first_word_ms: [] }, ...more });

async function main() {
  // Overview says "Ready" only when all three worked
  assert.equal(look(all(ai(works), part(works), part(works))).title, 'Ready');
  assert.deepEqual({ ...look(all(ai(null), part(works), part(works))) }, { cls: '', title: 'Set up, not tried yet', text: 'Ask something, or let the Echo test it.', act: 'Test now' });
  assert.equal(look(all(ai({ what: 'trying' }), part(null), part(null))).title, 'Trying it…');
  const refused = look(all(ai(works), part(is('key')), part(null)));
  assert.equal(refused.cls, 'bad'); assert.match(refused.text, /^The service that hears you did not accept its key\./); assert.equal(refused.act, 'Change…');
  assert.equal(look(all(ai(is('unreachable')), part(works), part(works))).act, 'Test again');
  // what is said when a test ended (app.js keepFocus says a [data-live] that changed): who, how, what to do, and not how long it took, or each question would be told
  const told = (code) => run(code).attrs['data-says'];
  look(all(ai(is('key')), part({ what: 'none', ms: 300, said: '' }, { now: { model: 'm' } }), part(is('unreachable')))); assert.equal(told('dirAiRow(dir.routes[0], 0)'), 'ChatGPT: Key refused. Put in a new key with Change. It said: its words');
  assert.equal(told("dirSpeechRow('listen')"), 'Listening: Works'); assert.match(told('homeStatus().kids[0]'), /^Not working\. ChatGPT did not accept its key\./);
  look(all(ai({ what: 'trying' }), part(null), part(null))); assert.equal(told('homeStatus().kids[0]'), 'Trying it… A short test of each service, once.');
  // a field is read with its help
  const field = run("(() => { const el = { setAttribute(k, v) { this[k] = v; } }; const f = dirField('x', 'X', el, 'One.', null, 'Two.'); return { about: el['aria-describedby'], ids: f.kids.slice(2).map((p) => p.id) }; })()");
  assert.deepEqual([field.about, [...field.ids]], ['x-help-0 x-help-1', ['x-help-0', 'x-help-1']]);
  // the speed: a step of the Echo's, or by voice something between two of them; saved as the step it was moved to
  const speedRow = (speed) => { ctx.d = { speed, speeds: [50, 85, 100, 130, 250] }; run("have(d)"); run(`row = null; { const plain = h; h = (tag, a, ...k) => Object.assign(plain(tag, a, ...k), a, { style: { setProperty() {} }, setAttribute(n, v) { this[n] = v; } }); row = dirSpeedRow(); h = plain; }`);
    const [r, out] = ctx.row.kids[1].kids[0].kids; return { r, says: out.textContent, spoken: r['aria-valuetext'] }; };
  ctx.row = null; assert.deepEqual([100, 85, 120].map((v) => { const x = speedRow(v); return [x.r.value, x.says, x.spoken]; }), [[2, 'Normal', 'Normal'], [1, '0.85×', '0.85×'], [3, '1.2×', '1.2×']]);
  // a second speech service that works stands in for the first; one that failed as well does not
  const first = part(is('unreachable'), { url: HOME, goes_to: HOME });
  assert.equal(look(all(ai(works), { ...first, backup: part(works) }, part(works))).title, 'Ready');
  assert.equal(look(all(ai(works), { ...first, backup: part(is('key')) }, part(works))).title, 'Not working');
  // only the next thing to set up
  const none = { has_key: false, goes_to: OPENAI, tried: null };
  // a new Echo is no fault, and is told what is free; the mark at the top says what its dot does
  assert.deepEqual({ ...look(all(null, none, none)) }, { cls: 'new', title: 'Almost there', text: 'No AI yet.', act: '' }); assert.equal(run('homeMissing()').length, 1);
  assert.match(run('homeMissing()[0][1]'), /To try it without paying, take Gemini\./); assert.deepEqual([...run('directMark()')], ['new', 'Almost there']);
  look(all(ai(is('key')), part(works), part(works))); assert.deepEqual([...run('directMark()')], ['bad', 'Not working']);
  // new versions: asked for once the Echo answers, while it does not look for them; after a No never again
  const asks = (d) => { look(d); return run('updAsks()'); }, ready = all(ai(works), part(works), part(works)); values.online_updates = 'off';
  assert.equal(asks(all(null, none, none)), false); assert.equal(asks(all(ai(null), part(works), part(works))), false); assert.equal(asks(ready), true);
  assert.match(run('homeStatus().text'), /Let the Echo look for them\?.*YesNo/);
  values.online_updates = 'release'; assert.equal(asks(ready), false); values.online_updates = 'off'; run('updNo()'); assert.equal(asks(ready), false); assert.doesNotMatch(run('homeStatus().text'), /look for them/);
  // one that looked and does not any more: somebody switched it off
  delete kept['updates-no']; assert.equal(asks(ready), true); assert.equal(asks({ ...ready, update: { channel: 'release' } }), false); assert.equal(asks(ready), false);
  // web search: asked for once in the first setup, when the Echo answers; an Echo that was set up before is not asked
  const search = (d) => { look({ connections: [], ...d }); return run('searchAsks()'); }; assert.equal(search(ready), false); run('searchFirst()');
  assert.equal(search(all(ai(null), part(works), part(works))), false); assert.equal(search(ready), true); assert.match(run('homeStatus().text'), /Let the AIs search the web\?.*go to Exa.*YesNo/);
  delete kept['updates-no']; assert.equal(asks(ready), false, 'two questions at once'); assert.equal(search({ ...ready, connections: [{ url: 'https://mcp.exa.ai/mcp/' }] }), false);
  run('searchNo()'); assert.equal(search(ready), false); run('searchFirst()'); assert.equal(search(ready), false, 'asked again after a No'); assert.doesNotMatch(run('homeStatus().text'), /search the web/); kept['updates-no'] = true;
  // the month: nothing before there are twenty questions, one line when all is well, and what went wrong most
  const month = (questions, unanswered, ms, failed = []) => { look({ ...ready, month: { questions, unanswered, usual_first_word_ms: ms, failed } }); return run('homeStatus().text').split('Answers this month')[1]; };
  const lost = (part, what, unanswered) => ({ part, what, times: 9, unanswered });
  assert.equal(month(19, 1, [2400, 2400], [lost('ai', 'busy', 1)]), undefined); assert.equal(month(20, 0, [2400, 2400], [lost('speak', 'down', 0)]), 'Usually 2.4 seconds to the first word');
  assert.equal(month(1312, 6, [1500, 2500], [lost('speak', 'down', 2), lost('ai', 'busy', 4)]), 'Usually 1.5 to 2.5 seconds to the first word6 of 1,312 questions were not answered, mostly because the AI was too busy.');
  assert.equal(month(30, 1, [0, 1500], [lost('listen', 'credit', 1)]), 'Usually less than 1.5 seconds to the first word1 of 30 questions was not answered, because the service that hears you had no credit left, or reached its spending limit.');
  assert.equal(month(30, 30, [], [lost('ai', 'model', 30)]), '30 of 30 questions were not answered, because the AI did not know the model.'); assert.match(month(30, 0, [10000, 0]), /^Usually more than 10 seconds/);
  // where the wait goes: nothing is said of it unless one part is more than half of it and a second and a half, and then only which
  const took = (p, usual_ms, by, times = 40) => ({ part: p, usual_ms, times, ...(by ? { by } : {}) }), usual = [took('end_of_request_pause', 400), took('upload_of_recording', 150, 'openai'), took('speech_to_text', 600, 'openai'), took('speaker_start', 90)];
  const slow = (ms, ...parts) => { look({ ...ready, month: { questions: 40, unanswered: 0, usual_first_word_ms: [ms, ms], failed: [], wait_parts: [...usual, ...parts] } }); return run('homeStatus().text').split('Answers this month')[1]; };
  assert.equal(slow(2400, took('ai_first_sentence', 900, 'Haiku'), took('voice_first_sound', 500, 'openai')), 'Usually 2.4 seconds to the first word');
  assert.equal(slow(3400, took('ai_first_sentence', 1400, 'Haiku'), took('voice_first_sound', 1000, 'openai')), 'Usually 3.4 seconds to the first word', 'no part is half of it');
  assert.equal(slow(4500, took('ai_first_sentence', 3000, 'Haiku'), took('voice_first_sound', 500, 'openai')), 'Usually 4.5 seconds to the first word, most of it waiting for Haiku');
  assert.equal(slow(4500, took('ai_first_sentence', 900, 'Haiku'), took('voice_first_sound', 2600, 'openai')), 'Usually 4.5 seconds to the first word, most of it waiting for the service that speaks');
  assert.equal(slow(2500, took('ai_first_sentence', 900, 'Haiku'), took('ai_first_sentence', 9000, 'Opus', 3), took('voice_first_sound', 500, 'openai')), 'Usually 2.5 seconds to the first word', 'an AI that is seldom asked is not the usual');
  assert.equal(slow(4500, took('ai_first_sentence', 3000, 'Haiku', 9), took('voice_first_sound', 500, 'openai')), 'Usually 4.5 seconds to the first word', 'too few to say');
  // an install that failed is said where it was pressed
  look({ ...ready, update: { channel: 'release', newer: true, latest: '2027.01.01.000000', url: '', failed: 'download failed: no answer' } }); assert.match(run('homeStatus().text'), /is readyDownload failed: no answer.*Install…/);
  values.mute = true; assert.deepEqual([look(ready).cls, look(ready).title], ['bad', 'Not ready']); assert.match(run('homeMissing()[0][1]'), /^To have it listen again: switch Mute off/);
  ctx.state.settings.push({ name: 'mute', type: 'bool', value: 1, until: Date.now() / 1000 + 3600, then: 'off' }); assert.match(run('homeMissing()[0][1]'), /^They come on again .*\. Sooner: switch Mute off/); ctx.state.settings.pop(); delete values.mute; delete values.online_updates; assert.deepEqual([...(look(ready), run('directMark()'))], ['ok', 'Answers directly']);
  assert.equal(look(all(ai(works, { goes_to: 'https://api.anthropic.com/v1' }), none, none)).title, 'Almost there'); assert.equal(run('homeMissing()').length, 1);

  // the Echo's own sentences: what they are, how far their translation is, and the household's language to choose: the one of now, this browser's, English, another
  const own = (o, more) => { ctx.d = { ...all(ai(works), part(works, { now: { model: 'm' } }), part(works, { now: { model: 'm', voice: 'v' } }), more), own: o }; run('have(d)'); return run('dirOwnSays()'); };
  assert.equal(own({ language: '', state: 'ready' }), 'For what the Echo says by itself: timers, reminders and when something is wrong.'); assert.match(own({ language: 'pt-BR', state: 'ready' }), /wrong\. Your AI translated them\.$/); assert.match(own({ language: 'ar', state: 'preparing' }), /translating them into Arabic: until then in English\.$/);
  assert.match(own({ language: 'x?', state: 'failed' }), /into x\? yet: the rest stays in English/); assert.doesNotMatch(run("dirSpeechRow('speak').text + dirSpeechRow('listen').text"), /English/);
  const choice = () => { const pick = run('dirOwnRow()').kids[1].kids[0]; return [pick.kids.find((o) => o.attrs.selected).text, pick.kids.map((o) => o.attrs.value)]; };
  own({ language: 'pt-BR', state: 'ready' }, { language: 'pt-BR' }); assert.deepEqual(choice(), ['Portuguese', ['pt-BR', 'de-AT', 'en-US', '']]); assert.equal(run('dirConfig(dir).browser'), undefined);
  own({ language: '', state: 'ready' }); assert.deepEqual(choice(), ['English', ['en', 'de-AT', '']]); assert.equal(run('dirConfig(dir).browser'), 'de-AT'); assert.equal(run('dirConfig(dir).language'), undefined);
  own({ language: 'de', state: 'ready' }, { routes: [] }); assert.equal(run('dirOwnRow()'), null);

  // a key is known by its address, and a save names none
  ctx.d = all(ai(works), part(works), part(works, { url: HOME, goes_to: HOME, has_key: false })); run('have(d)');
  assert.equal(run("dirHasKey({ api: 'openai' })"), true); assert.equal(run("dirHasKey({ api: 'openai', url: 'https://elsewhere.example/v1' })"), false); assert.equal(run("dirHasKey({ api: 'anthropic' })"), false);
  assert.doesNotMatch(run('JSON.stringify(dirConfig(dir))'), /key|keep|tried/);
  // a second AI at the same service with a key of its own: a save names it, wherever the AI is in the list, and what it began from
  ctx.d = all(ai(works), part(works), part(works), { rev: 'r1' }); ctx.d.routes.push(ai(works, { title: 'Work', own: 'x7' })); run('have(d)');
  assert.deepEqual(JSON.parse(run('JSON.stringify(dirConfig(dir))')).routes.map((r) => r.own), [undefined, 'x7']); assert.equal(run('dirConfig(dir).rev'), 'r1');
  assert.equal(run('dirShare({}).length'), 3);
  // a form's AI is found again in newer settings: moved, changed, gone
  ctx.was = ctx.d.routes[1]; const now = (...routes) => { ctx.now = { routes }; return run('dirWhere(now, was)'); };
  assert.equal(now({ ...ctx.was, tried: null }, ai(works)), 0); assert.equal(now(ai(works), { ...ctx.was, model: 'other' }), 1); assert.equal(now(ai(works)), -1);

  // hearing and speaking: what is really used is shown, with a word when that is not what was set, or has its last day
  const row = (s) => { ctx.d = all(ai(works), part(works, { now: { model: 'hears-1' } }), part(works, s)); return run("dir = d; dirSpeechRow('speak').text"); };
  assert.match(row({ now: { model: 'says-1', voice: 'one' } }), /says-1 · one/); assert.doesNotMatch(row({ now: { model: 'says-1', voice: 'one' } }), /does not have|ends the model/);
  assert.match(row({ model: 'old', voice: 'gone', now: { model: 'says-1', voice: 'one' } }), /says-1 · one.*does not have the model “old” or the voice “gone”/);
  assert.match(row({ model: 'old', now: { model: 'old', voice: 'one', ends: '2099-02-26' } }), /ends the model “old” on February 26, 2099/);
  // an AI as well, in turns and live
  const aiRow = (more) => { ctx.d = all(ai(works, more), part(works), part(works)); return run('dir = d; dirAiRow(dir.routes[0], 0).text'); };
  assert.doesNotMatch(aiRow({}), /does not have|ends the model/);
  assert.match(aiRow({ model: 'old', now: { model: 'new' } }), /new · OpenAI.*does not have the model “old”. The Echo uses “new” instead/);
  assert.match(aiRow({ live: { on: true, service: 'openai', model: 'talks-0', voice: 'gone' }, live_now: { model: 'talks-1', voice: '' }, live_tried: works }), /Live.*the model “talks-0” or the voice “gone”. The Echo uses “talks-1” and the usual voice instead/);
  // two buttons an AI, and Test tries what is live as well
  const buttons = (r) => { ctx.d = all(ai(works, r), part(works), part(works)); const found = []; const walk = (x) => { if (x && x.tag === 'button') found.push(x); ((x && x.kids) || []).forEach(walk); }; walk(run('dir = d; dirAiRow(dir.routes[0], 0)')); return found; };
  const two = buttons({ live: { on: true, service: 'openai' }, live_now: {}, live_tried: works }); assert.deepEqual(two.map((x) => x.text), ['Test', 'Change…']);
  answer = ctx.d; calls.length = 0; await two[0].attrs.onclick(); assert.deepEqual(calls.map((c) => c[2]), ['test 0', 'test live-0']);
  calls.length = 0; await buttons({})[0].attrs.onclick(); assert.deepEqual(calls.map((c) => c[2]), ['test 0']); answer = null;
  // a server with too little room: what to do, with nothing quoted where it said nothing
  ctx.d = all(ai({ what: 'room', ms: 900, said: '' }), part(works), part(works)); assert.match(run('dir = d; dirAiRow(dir.routes[0], 0).text'), /Too little room.*longer context/); assert.doesNotMatch(run('dirAiRow(dir.routes[0], 0).text'), /It said/);
  // an AI with a voice of its own says so, and what comes of it when the service does not have it; a save keeps it
  assert.match(aiRow({ voices: { [OPENAI]: 'two' } }), /OpenAI.* · voice two/); assert.doesNotMatch(aiRow({ voices: { [HOME]: 'two' } }), /voice two/);
  assert.deepEqual(JSON.parse(run('JSON.stringify(dirConfig(dir))')).routes[0].voices, { [HOME]: 'two' });
  ctx.d = all(ai(works, { voices: { [OPENAI]: 'two' } }), part(works), part(works), { voices_gone: [[HOME, 'two'], [OPENAI, 'one'], [OPENAI, 'two']] }); assert.match(run('dir = d; dirAiRow(dir.routes[0], 0).text'), /does not have the voice “two”, so ChatGPT speaks with the usual one/);
  ctx.d = all(ai(works, { voices: { [OPENAI]: 'two' } }), part(works), part(works), { voices_gone: [[HOME, 'two']] }); assert.doesNotMatch(run('dir = d; dirAiRow(dir.routes[0], 0).text'), /does not have the voice/);
  // which service an address is, and which need no other: the Echo knows that
  ctx.g = { url: `${GEMINI}/` }; assert.equal(run("dirServiceOf(g, 'think')"), 'gemini'); assert.equal(run("dirServiceOf({}, 'think')"), 'openai'); assert.equal(run("dirServiceOf({ api: 'anthropic' }, 'think')"), 'anthropic');
  assert.equal(run("dirServiceOf({ ...g, api: 'anthropic' }, 'think')"), 'other'); assert.equal(run(`dirServiceOf({ url: '${HOME}' }, 'think')`), 'other');
  assert.match(run('dirOneKey()'), /^One OpenAI or Gemini key does all three.* With Claude you also need/); assert.equal(run("dirPlaceOf({ url: g.url }, 'speak')"), 'In the cloud · Gemini'); assert.equal(run("dirPlaceOf({}, 'speak')"), 'In the cloud · OpenAI');
  assert.equal(run("dirSuggests('speak', { url: g.url.slice(0, -1) }).model"), 'says-2');
  assert.equal(run("dirSuggests('speak', {}).model"), 'says-1'); assert.equal(run("dirSuggests('speak', { url: 'http://192.168.1.20:8790/v1' }).model"), 'says-0');

  // the few to begin with are named in what the page says, and all are in the list for what they do
  assert.deepEqual([run("dirFew('think')"), run("dirFor('think')"), run("dirFor('speak')")].map((l) => [...l]), [['openai', 'anthropic', 'gemini'], ['openai', 'anthropic', 'gemini', 'many'], ['openai', 'gemini', 'voices']]);
  const list = (job) => { const s = run(`dirPickService('${job}')`), texts = (l) => l.filter(Boolean).map((o) => (o.tag === 'optgroup' ? [o.attrs.label, ...o.kids.map((x) => x.attrs.value)] : o.attrs.value)); return texts(s.kids); };
  assert.deepEqual(list('think'), ['openai', 'anthropic', 'gemini', ['More services', 'many'], 'other']); assert.deepEqual(list('listen'), ['openai', 'gemini', ['More services', 'voices'], 'other']);
  // one that does not think is not called by its name where an AI is, and what else its key does is what it does
  assert.equal(run("dirServiceOf({ url: 'https://voices.example/v1' }, 'think')"), 'other'); assert.equal(run("dirServiceOf({ url: 'https://voices.example/v1' }, 'speak')"), 'voices');
  assert.deepEqual(['openai', 'voices', 'many'].map((id) => run(`dirJobs(dir.services.${id})`)), ['The same key does listening, thinking and speaking.', 'The same key does listening and speaking.', '']);
  // an address that its api has anyway is not saved: it would count as set up without a key
  assert.deepEqual(['openai', 'anthropic', 'many'].map((id) => run(`dirUrl('${id}')`)), ['', '', 'https://many.example/v1']);
  // voices that the service names itself: by their names, wherever one is shown
  run("dirLists = { 'https://voices.example/v1': { models: [], voices: [{ id: 'x1', title: 'George' }, { id: 'x2', title: 'Sarah' }] } }"); const V = { url: 'https://voices.example/v1', goes_to: 'https://voices.example/v1' };
  const voices = (id, l) => { ctx.l = l; const o = run(`dirVoices(dir.services.${id}.speak, l)`); return [o.first, o.near].map((x) => Array.from(x, (v) => v.title || v.id)); };
  assert.deepEqual(voices('voices', [{ id: 'x1', title: 'George' }, { id: 'x2', title: 'Sarah' }]), [[], ['George', 'Sarah']]); assert.deepEqual(voices('voices', undefined), [[], []]); assert.deepEqual(voices('openai', undefined), [['one', 'two'], []]); assert.deepEqual(voices('other', undefined), [['zero'], []]);
  assert.match(row({ ...V, now: { model: 'says-4', voice: 'x1' } }), /Voices · says-4 · George/); assert.match(row({ ...V, voice: 'gone', now: { model: 'says-4', voice: 'x2' } }), /The Echo uses “Sarah” instead/); run('dirLists = {}');
  assert.match(row({ ...V, now: { model: 'says-4', voice: 'x1' } }), /says-4 · x1/);

  // what is offered: ours as far as the service has them, then what else fits, the newest first; of a long list only what is called as ours
  const offers = (job, ours, models) => { ctx.a = [job, ours, models]; const o = run('dirOffers(...a)'); return [o.first, o.near, o.rest].map((l) => Array.from(l, (m) => m.id)); };
  const ids = (...l) => l.map((id, i) => ({ id, created: 100 + i })), many = ids(...Array.from({ length: 30 }, (_, i) => `gpt-image-${i}`));
  assert.deepEqual(offers('think', ['ada-6-sun'], []), [['ada-6-sun'], [], []]);
  assert.deepEqual(offers('think', ['ada-6-sun', 'ada-6-moon'], ids('ada-5', 'ada-6-moon', 'ada-7-sun')), [['ada-6-moon'], ['ada-7-sun', 'ada-5'], []]);
  assert.deepEqual(offers('think', ['ada-6-sun'], [...many, ...ids('ada-6-sun', 'ada-7-sun', 'ada-7-sun-2027-01-01', 'ada-7-sun-audio', 'ada-8-sun')]).slice(0, 2), [['ada-6-sun'], ['ada-8-sun', 'ada-7-sun']]);
  assert.equal(offers('think', ['ada-6-sun'], [...many, ...ids('ada-6-sun', 'ada-7-sun-audio')])[2].length, 31);
  assert.deepEqual(offers('live', ['ada-live-1'], [{ id: 'ada-9', does: ['think'] }, { id: 'ada-live-1', does: ['live'] }, { id: 'ada-talk-2', does: ['live'] }]), [['ada-live-1'], ['ada-talk-2'], ['ada-9']]);
  // where the service says which are for speech, only those; where it says that of none, all
  const tells = [{ id: 'v-1', does: ['speak'] }, { id: 'v-2', does: ['speak'] }, { id: 'v-3', does: [] }];
  assert.deepEqual(offers('speak', ['v-1'], tells), [['v-1'], ['v-2'], ['v-3']]); assert.deepEqual(offers('listen', ['ear-1'], tells)[1], []); assert.deepEqual(offers('listen', ['ear-1'], [{ id: 'g-2', does: ['think'] }, { id: 'g-3' }])[1], ['g-3', 'g-2']);
  assert.deepEqual(offers('think', [], [{ id: 'b-3.5' }, { id: 'b-10' }, { id: 'b-4' }])[1], ['b-10', 'b-4', 'b-3.5']);

  // how something comes again, as one says it, and when that is
  const words = { once: '', 'FREQ=DAILY': 'Every day', 'FREQ=DAILY;INTERVAL=3': 'Every 3 days', 'FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR': 'Monday to Friday', 'FREQ=WEEKLY;BYDAY=SA,SU': 'Every weekend', 'FREQ=WEEKLY;BYDAY=TH': 'Every Thursday',
    'FREQ=WEEKLY;BYDAY=MO,WE,FR': 'Mon, Wed and Fri', 'FREQ=WEEKLY;INTERVAL=2;BYDAY=TU': 'Every other Tuesday', 'FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,TH': 'Every other week on Mon and Thu', 'FREQ=WEEKLY;INTERVAL=3;BYDAY=TU': 'Every 3 weeks on Tuesday',
    'FREQ=MONTHLY;BYMONTHDAY=1,15': 'Every month on the 1st and 15th', 'FREQ=MONTHLY;BYMONTHDAY=22': 'Every month on the 22nd', 'FREQ=MONTHLY;BYMONTHDAY=12': 'Every month on the 12th', 'FREQ=MONTHLY;BYMONTHDAY=31': 'Every month on the last day',
    'FREQ=MONTHLY;BYDAY=1MO': 'Every month on the first Monday', 'FREQ=MONTHLY;INTERVAL=3;BYDAY=-1FR': 'Every 3 months on the last Friday', 'FREQ=MONTHLY;BYDAY=2TU,4TU': 'Every month on the second and fourth Tuesday',
    'FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=29': 'Every year on February 29', 'FREQ=YEARLY;BYMONTH=5;BYDAY=2SU': 'Every year on the second Sunday of May', 'FREQ=MINUTELY;INTERVAL=90': 'Every 90 minutes', 'FREQ=HOURLY': 'Every hour', 'FREQ=HOURLY;INTERVAL=8': 'Every 8 hours' };
  run("for (const f of ['toLocaleDateString', 'toLocaleTimeString']) { const own = Date.prototype[f]; Date.prototype[f] = function (l, o) { return own.call(this, 'en-US', o); }; }");
  for (const [rule, said] of Object.entries(words)) assert.equal(run(`homeRepeat('${rule}')`), said);
  const when = (rule, t = 'new Date(2031, 0, 6, 7, 30)') => run(`homeWhen(${t}.getTime(), '${rule}')`).replace(/\s/g, ' ');
  assert.equal(when('FREQ=WEEKLY;BYDAY=MO'), 'Every Monday at 7:30 AM'); assert.equal(when('FREQ=WEEKLY;BYDAY=MO,TH'), 'Mon and Thu at 7:30 AM, next: Monday'); assert.equal(when('once'), 'Monday, January 6 at 7:30 AM');
  assert.equal(when('FREQ=WEEKLY;INTERVAL=2;BYDAY=MO'), 'Every other Monday at 7:30 AM, next: Monday, January 6'); assert.equal(when('FREQ=DAILY;UNTIL=20310110T235900'), 'Every day at 7:30 AM, until Friday, January 10');
  assert.equal(when('FREQ=MINUTELY;INTERVAL=90;UNTIL=20310106T103000'), 'Every 90 minutes, next: Monday, January 6 at 7:30 AM, until 10:30 AM');

  // the phone's address: a name that is made up is one ntfy takes, another each time; with a token as ntfy reads it back (server_auth.go)
  const made = new Set(Array.from({ length: 200 }, () => run('phoneName()'))); assert.equal(made.size, 200); for (const n of made) assert.match(n, /^echo(-[a-hjkmnp-z2-9]{4}){3}$/);
  assert.equal(run("phoneAddress('https://x.example/t', '')"), 'https://x.example/t');
  for (const token of ['tk_abc', 'tk_abcd', 'tk_a?>~~?']) { ctx.t = token; const q = run("phoneAddress('https://x.example/t', t)").split('?auth=')[1]; assert.match(q, /^[\w-]+$/); assert.equal(Buffer.from(q, 'base64url').toString(), `Bearer ${token}`); }

  const find = (n, tag, out = []) => { if (n && n.attrs) { if (n.tag === tag) out.push(n); (n.kids || []).forEach((k) => find(k, tag, out)); } return out; };
  // a server at home with a certificate no authority vouches for: said where it is used, and trusted by the very fingerprint that was shown
  const at = 'nas.lan:8443', NAS = `https://${at}/v1`, A = 'ab'.repeat(32), B = 'cd'.repeat(32), cert = (more) => ({ at, pin: '', now: A, names: 'nas.lan', until: '2036-01-01', known: false, good: false, ...more });
  ctx.connAll = () => [];
  const nas = (...certs) => { ctx.d = { ...all(ai(is('cert'), { url: NAS, goes_to: NAS }), part(works), part(works)), certs }; run('have(d)'); ctx.u = NAS; }, says = () => run('certSays(u)');
  nas(cert()); assert.match(run('dirAiRow(dir.routes[0], 0).text'), /Not trusted.*It shows a certificate of its own.*Look at it…/); assert.equal(run("certSays('https://nas.lan/v1')"), null); assert.equal(run("certSays('http://nas.lan:8443/')"), null);
  assert.equal(run("certAt('https://api.openai.com/v1')"), 'api.openai.com:443'); assert.equal(run("certPrint('" + A + "').text").replace(/\n/g, ':'), Array(32).fill('AB').join(':'));
  // the certificate stands in place of Test, wherever such a server is used: no third button
  const names = (what) => find(run(what), 'button').map((b) => b.text), pair = ['Look at it…', 'Change…'];
  assert.deepEqual(names('dirAiRow(dir.routes[0], 0)'), pair); ctx.d.listen = part(is('cert'), { goes_to: NAS, now: { model: 'm' } }); ctx.d.speak = part(works, { now: { model: 'm' } }); run('have(d)'); assert.deepEqual(names("dirSpeechRow('listen')"), pair); assert.deepEqual(names("dirSpeechRow('speak')"), ['Test', 'Change…']);
  // the trusted ones have a part of the page while there are any, and no other part comes or goes with it
  const plain = ctx.h; ctx.h = (...a) => { const e = plain(...a); return { ...e, classList: { toggle: (c, on) => { e.hidden = on; } }, replaceChildren: () => {}, shown: () => !e.hidden }; };
  const fold = run('certFold()'), there = (certs) => { ctx.d = { ...ctx.d, certs }; run('have(d)'); fold.redraw(); return fold.shown(); };
  assert.deepEqual([there([cert()]), there([cert({ pin: A, now: '' })]), there([])], [false, true, false]); ctx.h = plain; nas(cert());
  const click = async (yes) => { let asked = null; ctx.ask = async (o) => { asked = o; return yes; }; calls.length = 0; answer = ctx.d; await find(run('certBtn("k", u)'), 'button')[0].attrs.onclick(); return [asked, calls.map((c) => c[2])]; };
  let [asked, sent] = await click(false); assert.equal(asked.title, 'Trust this server?'); assert.match(asked.body.map((b) => b.text || b).join(' '), /AB:AB.*nas\.lan.*2036/s); assert.deepEqual(sent, []);
  [, sent] = await click(true); assert.deepEqual(sent, [`trust ${at} ${A}`, 'test 0']);
  ctx.d.calendars = [{ title: 'Else', goes_to: 'https://cal.example' }, { title: 'Home', goes_to: `https://${at}` }]; run("have(d); phone = { set: true, goes_to: 'https://nas.lan:8443', last: { busy: false, ok: false, why: '' } }");
  [, sent] = await click(true); await new Promise(setImmediate); assert.deepEqual(calls.map((c) => `${c[1]} ${c[2]}`).slice(1).sort(), ['/api/direct test 0', '/api/direct test calendar-1', '/api/phone test']); run('phone = null');
  nas(cert({ pin: A, now: B })); assert.match(says().text, /another certificate than the one you trusted/); [asked, sent] = await click(true); assert.equal(asked.danger, true); assert.match(asked.body.map((b) => b.text || b).join(' '), /AB:AB.*CD:CD/s); assert.equal(sent[0], `trust ${at} ${B}`);
  nas(cert({ pin: A, now: B, good: true })); [, sent] = await click(true); assert.equal(sent[0], `untrust ${at}`);
  nas(cert({ pin: A, now: '' })); assert.equal(says(), null); assert.equal(run('certPins().length'), 1);
  ctx.d.certs = [cert()]; assert.deepEqual({ ...look(ctx.d) }, { cls: 'bad', title: 'Not working', text: 'ChatGPT shows a certificate that the Echo cannot check. Nothing was sent to it.', act: 'Look at it…' });
  // one that is not offered (a public one) has no button, only what to do
  nas(); assert.equal(says(), null); assert.deepEqual(names('dirAiRow(dir.routes[0], 0)'), ['Test', 'Change…']); assert.match(run('dirAiRow(dir.routes[0], 0).text'), /Nothing was sent to it/); answer = null;

  // ticked off a list: by what the entry is known by, not by its words
  ctx.d = { ...all(ai(works), part(works), part(works)), lists: [{ list: 'shopping', items: ['Milk', 'Milk chocolate'], marks: ['#1', '#2'] }] }; run('have(d)'); calls.length = 0; answer = ctx.d;
  await find(run('homeLists()'), 'button').find((b) => b.attrs['aria-label'] === 'Done: Milk chocolate').attrs.onclick(); assert.equal(calls[0][2], 'list {"do":"remove","marks":["#2"]}'); answer = null;

  // what a card reads: an answer that a later request overtook is not taken, and it is read again as soon as the card says
  const at_ = ctx.curPage, call = ctx.echo.call, open = []; ctx.curPage = 'ai'; ctx.echo.call = (how, path, body) => new Promise((f) => open.push((v) => f({ json: () => v })));
  run("var got = [], card_ = directReads('/api/x', (r) => got.push(r), () => 1234)"); timers.length = open.length = 0;
  let reading = run('card_.read()'), posting = run("card_.post('on')"); open[1]('new'); await posting; open[0]('old'); await reading; assert.deepEqual([...run('got')], ['new']); assert.deepEqual(timers, [1234]);
  reading = run('card_.read()'); open[2]('next'); await reading; assert.deepEqual([...run('got')], ['new', 'next']); ctx.curPage = 'overview'; reading = run('card_.read()'); open[3]('last'); await reading; assert.deepEqual(timers, [1234, 1234], 'asked again though nobody looks'); ctx.curPage = at_; ctx.echo.call = call;

  // the timers of the other rooms: under the room's name, without buttons; one that was not reached is said to be so, and of one with nothing nothing
  const pasta = { number: 1, kind: 'timer', text: 'pasta', rings: false, snoozed: false, total_s: 600, left_s: 300, repeat: 'once', with: '' }, whole = (r) => (r && typeof r === 'object' ? (r.kids.length ? r.kids.map(whole).filter(Boolean).join(' ') : r.text) : r ? String(r) : '').trim();
  const page = ctx.curPage; ctx.curPage = 'overview'; calls.length = 0; answer = [{ echo: 'Kitchen', timers: [pasta] }, { echo: 'Attic', why: 'it does not answer now' }, { echo: 'Hall', timers: [] }];
  ctx.d = { ...all(ai(works), part(works), part(works)), timers: [], known: 3 }; await run('dir = d, homeOthers()'); assert.deepEqual(calls.map((c) => c.slice(0, 2)), [['GET', '/api/direct-timers']]);
  const card = run('homeTimers()'); assert.match(whole(card), /Nothing is planned here\..*Kitchen Pasta timer (5:00|4:59) rings at .*Attic What is set there cannot be shown: it does not answer now\./); assert.doesNotMatch(whole(card), /Hall/); assert.deepEqual(find(card, 'button').map((b) => b.text), ['Plan something…']);
  const pill = { ...pasta, kind: 'reminder', text: 'pill', until_done: true }, row_ = (t) => { ctx.d = t; return whole(run('homeTimer(d, Date.now())')); };
  assert.match(row_(pill), / at .*, until it is done$/); assert.match(row_({ ...pill, snoozed: true }), /Not done yet$/); ctx.d = run('dir');
  calls.length = 0; answer = []; ctx.d = { ...ctx.d, known: 0 }; await run('dir = d, homeOthers()'); await run('homeOthers()'); assert.equal(calls.length, 1, 'an Echo alone asks nobody'); assert.match(whole(run('homeTimers()')), /Nothing is planned\. Say/); ctx.curPage = page; answer = null;

  // a coding agent: one line per system, which fetches this version's own program and brings the code; who is connected; and no line where the build is not published
  const SRC = 'https://raw.githubusercontent.com/o/r/0123abc', [win, unix] = run(`agentLines('${SRC}', '192.168.1.50:28931', 'echo_c0de')`);
  assert.deepEqual([...win], ['On Windows, in PowerShell', `powershell -NoProfile -c "& ([scriptblock]::Create((irm ${SRC}/desk/connect.ps1))) ${SRC} 192.168.1.50:28931 echo_c0de"`]);
  assert.deepEqual([...unix], ['On macOS or Linux, in a terminal', `curl -fsSL ${SRC}/desk/connect.sh | sh -s -- ${SRC} 192.168.1.50:28931 echo_c0de`]);
  const agents = (programs, source, there = programs, old = []) => { ctx.d = { ...all(ai(works), part(works), part(works)), programs, there, old, update: { channel: 'off', source } }; return run('dir = d, agentRow()'); }, texts = (r) => find(r, 'button').map((b) => b.text);
  assert.deepEqual(texts(agents([], SRC)), ['Connect a coding agent…']); assert.doesNotMatch(agents([], SRC).text, /Connected|not published/);
  assert.match(agents(['Work PC'], SRC).text, /Connected: Work PC/); assert.deepEqual(texts(agents(['Work PC'], SRC)), ['Disconnect…', 'Connect another…']);
  assert.match(agents(['Work PC', 'Laptop'], SRC, ['Laptop']).text, /Connected: Laptop\. Off or away now: Work PC/); assert.doesNotMatch(agents(['Work PC'], SRC, []).text, /Connected:/);
  assert.doesNotMatch(agents(['Work PC'], SRC).text, /older/); assert.match(agents(['Work PC', 'Laptop'], SRC, undefined, ['Laptop']).text, /The program on Laptop is older than this Echo.*“Connect another…”/); assert.doesNotMatch(agents(['Laptop'], '', undefined, ['Laptop']).text, /older/);
  assert.deepEqual(texts(agents(['Work PC', 'Laptop'], SRC)), ['Disconnect Work PC…', 'Disconnect Laptop…', 'Connect another…']);
  assert.deepEqual(texts(agents(['Work PC'], '')), ['Disconnect…']); assert.match(agents([], '').text, /not published/);
  answer = { ...ctx.d, programs: [] }; ctx.ask = async (q) => { assert.equal(q.title, 'Disconnect Work PC?'); return true; }; calls.length = 0;
  await find(agents(['Work PC'], SRC), 'button')[0].attrs.onclick(); assert.equal(calls[0][2], 'serve forget Work PC'); answer = null;

  // once the computer is connected, the window with the line says what to do next
  let then = ''; const was = { dirCopy: ctx.dirCopy, dirSecret: ctx.dirSecret, dirRefresh: ctx.dirRefresh, setTimeout: ctx.setTimeout };
  agents(['Work PC'], SRC); ctx.dir_ = ctx.d; Object.assign(ctx, { matchMedia: () => ({ matches: false }), setTimeout: (f) => f(), dirSecret: async () => 'echo_c0de', dirRefresh: async () => { ctx.dir_.joined = 1; },
    dirCopy: () => ({ dlg: { open: true }, body: { append: (status) => Object.assign(status, { scrollIntoView: () => {}, replaceChildren: (...k) => { then = k.map((x) => x.text || x).join(''); } }) } }) });
  ctx.location = { hostname: '192.168.1.50' }; await run('agentOn()'); Object.assign(ctx, was);
  assert.match(then, /^Connected: Work PC\. Now start your coding agent there anew, then say: “Alexa, what are my agents doing\?”/);

  // a phone cannot paste the line into the computer's terminal: it gets this page's address to open there, and no code is made until somebody wants the line all the same
  const windows = [], kids = []; let codes = 0; agents([], SRC); Object.assign(ctx, { matchMedia: (q) => ({ matches: q === '(pointer: coarse)' }), dirSecret: async () => `code-${++codes}`,
    dirCopy: (title, texts, intro) => { const w = { title, texts, intro, dlg: { open: false, close() {} }, body: { append: (...k) => kids.push(...k) } }; windows.push(w); return w; } });
  await run('agentOn()'); assert.deepEqual([windows.length, codes, windows[0].texts[0][1]], [1, 0, 'http://192.168.1.50:80']); assert.match(windows[0].intro, /^This takes a computer: the one where your coding agent runs\./);
  await find({ attrs: {}, kids }, 'button').find((b) => /^Show the line/.test(b.text)).attrs.onclick(); await new Promise((f) => setImmediate(f)); assert.equal(codes, 1); assert.match(windows[1].texts[0][1], /code-1/); Object.assign(ctx, was);

  // the Overview asks once the Echo answers, after its other questions, and no more once a computer was connected or after "Not now"; a build without a line has nothing to ask
  const connects = (d) => { ctx.d = { ...ready, connections: [], programs: [], update: { channel: 'release', source: SRC }, ...d }; run('have(d)'); return run('agentAsks()'); }; delete kept['agents-no'];
  assert.equal(connects(all(ai(null), part(works), part(works), { update: { source: SRC } })), false); assert.equal(connects({ update: { channel: 'release' } }), false); assert.equal(connects(), true);
  assert.match(run('homeStatus().text'), /Connect your coding agent\?Claude Code, Codex or OpenCode asks you here when it needs you, and takes a task by voice\.Connect…Not now/);
  const its = kept['search-ask']; kept['search-ask'] = true; assert.equal(connects(), false, 'two questions at once'); kept['search-ask'] = its;
  assert.equal(connects({ programs: ['Work PC'] }), false); assert.equal(connects(), false, 'asked again after it was disconnected'); delete kept['agents-no'];
  assert.equal(connects(), true); run('agentNo()'); assert.equal(connects(), false); assert.doesNotMatch(run('homeStatus().text'), /Connect your coding agent/);

  // a setting that a voice can change has the Echo's own words for it, at night too, and says when it is over; outside direct mode app.js's are back
  const WORDS = 'No Drop In, nothing from coding agents', before = ctx.state; Object.assign(ctx, { updStatus: () => null, PAGES: [], LAYOUT: { lights: [] }, SUB: { do_not_disturb: 'HA', night_do_not_disturb: 'HA', mute: 'M' },
    HELP: { do_not_disturb: { help: 'x' }, night_do_not_disturb: {}, speech_language: {}, online_updates: { status: () => null } },
    state: { settings: [{ name: 'do_not_disturb', type: 'bool', value: 1, about: WORDS, until: Date.now() / 1000 + 3600, then: 'off' }, { name: 'mute', type: 'bool', value: 0 }] } });
  run(read('direct_words.js')); run('directWords(true)'); assert.deepEqual([ctx.SUB.do_not_disturb, ctx.SUB.night_do_not_disturb, ctx.SUB.mute], [WORDS, WORDS, 'M']);
  assert.match(ctx.HELP.do_not_disturb.status().text, /^Until .+, then off$/); ctx.state.settings[0].until = undefined; assert.equal(ctx.HELP.do_not_disturb.status(), '');
  run('directWords(false)'); assert.deepEqual([ctx.SUB.do_not_disturb, ctx.SUB.night_do_not_disturb, ctx.HELP.do_not_disturb.status], ['HA', 'HA', undefined]); ctx.state = before;

  // the first answer is asked for in a hidden window too, again soon when it failed, and anew when the window is looked at
  run('dir = null'); ctx.document.hidden = true; calls.length = timers.length = 0;
  const error = console.error; console.error = () => {}; await run('dirRefresh()'); console.error = error;
  assert.equal(calls.length, 1); assert.deepEqual(timers, [2000]);
  answer = all(ai(works), part(works), part(works)); await run('dirRefresh()'); assert.equal(calls.length, 2);
  await run('dirRefresh()'); assert.equal(calls.length, 2, 'asked while nobody looks');
  ctx.document.hidden = false; listeners.visibilitychange(); assert.equal(calls.length, 3);
  console.log('web direct: ok');
}
main().catch((e) => { console.error(e); process.exit(1); });
