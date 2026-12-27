// Overview in direct mode: ready or not and why, who answers to which name, where speech is worked out, alarms, timers,
// reminders and routines, the lists (direct_lists.js), the last trouble, and what to try.  What it shows is GET /api/direct (direct.js dirRefresh) and the page's
// state; the countdowns run here between two answers.  And the wake word's card on the Wake word page: picking the word is
// Home Assistant's select in the other modes.

let homeBox = null, homeTick = null, homeAsked = false, homeSig = '';

const homeWake = () => { const w = ((dir && dir.wake) || []).filter((x) => x.on); return w.length ? w[0].name.replace(/ \([a-zA-Z-]+\)$/, '') : 'Alexa'; };
const homeWho = (who) => who === 'Listening' ? 'The service that hears you' : who === 'Speaking' ? 'The service that speaks' : who;
const dirAgo = (s) => s < 90 ? 'just now' : s < 5400 ? `${Math.round(s / 60)} minutes ago` : s < 172800 ? `${Math.round(s / 3600)} hours ago` : `${Math.round(s / 86400)} days ago`;

// What keeps the Echo from answering, the first thing first: [what, what to do, the form for it].  Of the services only the next
// one to set up: its key may do the rest
function homeMissing() {
  const out = [];
  if (settingValue('mute')) out.push(['The microphones are off', 'Switch Mute off below, or press the microphone button on the Echo.', null]);
  if (!dir.routes.length) out.push(['No AI yet', `${dirOneKey()} To try it without paying, take ${dirOr(dirFew('think').filter((id) => dir.services[id].free))}.${dir.echos.length ? ' Or copy it all from another Echo: on its AI page, under Your other Echos.' : ''}`, () => dirAiForm()]);
  else if (!dirReady(dir.listen)) out.push(['Nothing turns your voice into words yet', `It needs a speech service: one ${dirOr(dirFew('listen', 'speak'))} key does listening and speaking.`, () => dirSpeechForm('listen')]);
  else if (!dirReady(dir.speak)) out.push(['Nothing reads the answers aloud yet', `It needs a speech service, such as ${dirOr(dirFew('speak'))}.`, () => dirSpeechForm('speak')]);
  if (state.clock && state.clock.warn) out.push(['The Echo does not know the time yet', 'It asks the internet for it: check that it is online. Until then no alarm rings, and no reminder comes.', '#/system/clock']);
  return out;
}
// The three that a question needs, each as it did last: [its place for a test, who, how, where].  A second speech service stands in
function homeChain() {
  const best = (w) => { const b = dir[w].backup; return dirFailed(dir[w].tried) && b && !dirFailed(b.tried) ? [`${w}-backup`, b] : [w, dir[w]]; };
  return [['0', dir.routes[0], dir.routes[0].title], [...best('listen'), homeWho('Listening')], [...best('speak'), homeWho('Speaking')]].map(([at, s, who]) => [at, who, s.tried, s.goes_to]);
}
// [class, icon, title, text, button] for the head, and for the mark at the top of the page (app.js renderTop)
function homeHow() {
  const bad = homeMissing(), t = dir.trouble;
  // something to set up is no fault: that is one with nothing to press here
  if (bad.length) return bad[0][2] instanceof Function ? ['new', 'sparkle', 'Almost there', `${bad[0][0]}.`] : ['bad', 'warn', 'Not ready', `${bad[0][0]}.`];
  const chain = homeChain(), failed = chain.find(([, , x]) => dirFailed(x)), todo = chain.filter(([, , x]) => !x).map(([at]) => at);
  if (failed) { const [, does, fix] = dirDid(failed[2].what), cert = failed[2].what === 'cert' && certOf(failed[3]); return ['bad', 'warn', 'Not working', `${failed[1]} ${does}. ${cert ? 'Nothing was sent to it.' : fix}`,
    cert ? dirBtn('mend', 'Look at it…', () => certLook(cert)) : ['key', 'model'].includes(failed[2].what) ? dirBtn('mend', 'Change…', () => (failed[0] === '0' ? dirAiForm(0) : dirSpeechForm(...failed[0].split('-')))) : dirBtn('mend', 'Test again', () => dirTry(failed[0]))]; }
  if (chain.some(([, , x]) => x && x.what === 'trying')) return ['', 'refresh', 'Trying it…', 'A short test of each service, once.'];
  if (todo.length) return ['', 'talk', 'Set up, not tried yet', 'Ask something, or let the Echo test it.', dirBtn('try', 'Test now', () => dirTry(...todo))];
  if (t) return ['warn', 'warn', 'Something went wrong last time', `${homeWho(t.who)} ${dirDid(t.what)[1]} (${dirAgo(t.ago_s)}). ${dirDid(t.what)[2]}`, h('a', { class: 'home-go', href: '#/ai' }, 'Look')];
  return ['ok', 'check', 'Ready', `Say “${homeWake()}”, then ask. ${dir.routes[0].title} answers.`];
}

// The mark at the top of every page: [class, text].  Never a red dot beside good words
function directMark() {
  const [cls, , title] = dir ? homeHow() : [''];
  return [cls, ['new', 'bad'].includes(cls) ? title : 'Answers directly'];
}

// The part of the wait for the first word that stands out, as the end of that sentence: one that is more than half of the wait, and a second and a half.
// Each part counts with the service that did it most.  '' when none does, which is the usual
function homeSlow(parts) {
  const who = { end_of_request_pause: () => 'the end of your request', speech_to_text: () => homeWho('Listening'), ai_first_sentence: (x) => x.by || 'The AI', voice_first_sound: () => homeWho('Speaking') };
  const each = Object.keys(who).map((p) => parts.filter((x) => x.part === p).sort((a, b) => b.times - a.times)[0]).filter(Boolean);
  const all = each.reduce((n, x) => n + x.usual_ms, 0), top = each.sort((a, b) => b.usual_ms - a.usual_ms)[0];
  return top && top.times >= 10 && top.usual_ms >= 1500 && top.usual_ms * 2 > all ? `, most of it waiting for ${who[top.part](top).replace(/^The/, 'the')}` : '';
}

// How well questions were answered this month: [how soon, what went wrong or null]; null while they are too few to say anything
function homeMonth() {
  const { questions, unanswered, failed, usual_first_word_ms: [from, to] } = dir.month, s = (ms) => (ms / 1000).toFixed(1).replace(/\.0$/, '');
  if (questions < 20) return null;
  const soon = from === undefined ? null : `Usually ${from === to ? (from / 1000).toFixed(1) : !from ? `less than ${s(to)}` : !to ? `more than ${s(from)}` : `${s(from)} to ${s(to)}`} seconds to the first word${homeSlow(dir.month.wait_parts || [])}`;
  const why = failed.filter((x) => x.unanswered).sort((a, b) => b.unanswered - a.unanswered), who = { listen: homeWho('Listening'), speak: homeWho('Speaking'), ai: 'The AI' };
  const did = (x) => `${who[x.part]} ${dirDid(x.what)[1]}`.replace(/^The/, 'the').replace(/ (has|does|shows) /, (_, w) => ` ${{ has: 'had', does: 'did', shows: 'showed' }[w]} `);
  return [soon, why.length ? `${unanswered} of ${questions.toLocaleString()} questions ${unanswered === 1 ? 'was' : 'were'} not answered, ${why.length > 1 ? 'mostly ' : ''}because ${did(why[0])}.` : null];
}

function homeStatus() {
  const bad = homeMissing(), [cls, ic, title, text, act] = homeHow(), month = homeMonth();
  const row = (label, val, sub, ctl) => h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, label), h('div', { class: 'row-val' }, val), sub ? h('p', { class: 'help' }, sub) : null), ctl ? h('div', { class: 'ctl btns' }, ctl) : null);
  const named = dir.routes.slice(1).filter((x) => x.names.length);
  const where = { home: 'At home', cloud: 'In the cloud' }, both = dir.hears === dir.speaks;
  // the second service stands in while the first is down: not where it was meant to go
  const first = (w) => { const b = dir[w].backup; return !b ? dir[w] : dir.wish && dir[w].home !== (dir.wish === 'home') && b.home === (dir.wish === 'home') ? b : dir[w]; };
  const stands = ['listen', 'speak'].some((w) => dir[w].backup && (first(w).home ? 'home' : 'cloud') !== (w === 'listen' ? dir.hears : dir.speaks));
  return h('div', { class: 'card home-now' },
    h('div', { class: 'home-head ' + cls, role: 'status' }, h('span', { class: 'home-ic' }, icon(ic)), h('div', { class: 'grow' }, h('h3', {}, title), h('p', {}, text)), act || null),
    bad.map(([what, how, to], i) => h('div', { class: 'row info' }, h('div', { class: 'row-t' }, i ? h('div', { class: 'row-label' }, what) : null, h('p', { class: 'help' }, how)), to ? h('div', { class: 'ctl' }, typeof to === 'string' ? h('a', { class: 'home-go', href: to }, 'Look') : dirBtn('set up', 'Set up…', to, { class: 'primary' })) : null)),
    updNew() ? row('Update', `Version ${dir.update.latest} is ready`, dir.update.busy ? `Installing: ${dir.update.percent} %` : [dir.update.failed ? [big(dir.update.failed), h('br', {})] : null, updNotes()], dir.update.busy ? null : updBtn('update', 'Install…', { class: 'primary' })) : null,
    named.length ? row('Others answer by name', dirAnd(named.map((x) => `“${x.names[0]}”`)), `Say it first: “${homeWake()}, ${named[0].names[0]}, …”`) : null,
    dir.hears && !bad.length ? row('Your speech is handled', both ? where[dir.hears] : `Hearing: ${where[dir.hears].toLowerCase()} · Speaking: ${where[dir.speaks].toLowerCase()}`,
      (stands ? 'The service that comes first did not answer lately, so the second one stands in. ' : '')
      + (both && dir.hears === 'home' ? 'Your voice stays in your home. The words of a question go to the AI that answers.' : both ? 'The sound of your question goes to an online service, after the wake word only.' : 'After the wake word only.')) : null,
    month && !bad.length ? row('Answers this month', month[0] || month[1], month[0] && month[1]) : null,
    searchAsks() ? row('Web search', SEARCH_ASK, `For news, sports or opening hours. ${SEARCH_SAYS}`, [dirBtn('search yes', 'Yes', searchYes), dirBtn('search no', 'No', searchNo)]) : null,
    updAsks() ? row('New versions', 'Let the Echo look for them?', 'Nothing is installed until you press it.', [dirBtn('update yes', 'Yes', updYes), dirBtn('update no', 'No', updNo)]) : null);
}

const big = (s) => s && s[0].toUpperCase() + s.slice(1);
const homeLeft = (s) => { const n = Math.max(0, Math.round(s)), p = (x) => String(x).padStart(2, '0'); return n >= 3600 ? `${Math.floor(n / 3600)}:${p(Math.floor(n % 3600 / 60))}:${p(n % 60)}` : `${Math.floor(n / 60)}:${p(n % 60)}`; };
const WEEK = ['MO', 'TU', 'WE', 'TH', 'FR', 'SA', 'SU'], homeDay = (d) => new Date(2024, 0, 1 + WEEK.indexOf(d));     // (that was a Monday)
// RULE, how something comes again as the Echo has it (a calendar's RRULE, direct_repeat.h), as one says it; nothing for 'once'
function homeRepeat(rule) {
  const r = Object.fromEntries(rule.split(';').map((x) => x.split('='))), n = Number(r.INTERVAL || 1), list = (v) => (v ? v.split(',') : []), name = (d, weekday) => homeDay(d).toLocaleDateString([], { weekday });
  const every = (unit) => (n === 1 ? `Every ${unit}` : n === 2 ? `Every other ${unit}` : `Every ${n} ${unit}s`), nth = (x) => `${x}${[, 'st', 'nd', 'rd'][x % 100 > 10 && x % 100 < 14 ? 0 : x % 10] || 'th'}`;
  const days = list(r.BYDAY), at = (d) => (+d.slice(0, -2) < 0 ? 'last' : [, 'first', 'second', 'third', 'fourth', 'fifth'][+d.slice(0, -2)]);
  // "the first Monday", "the second and fourth Tuesday", "the 1st and 15th"
  const place = () => days.length ? `the ${dirAnd([...new Set(days.map(at))])} ${dirAnd([...new Set(days.map((d) => name(d.slice(-2), 'long')))])}` : `the ${dirAnd(list(r.BYMONTHDAY).map((d) => (d === '31' ? 'last day' : nth(+d))))}`;
  switch (r.FREQ) {
    case 'MINUTELY': return `Every ${n} minutes`;
    case 'HOURLY': return n === 1 ? 'Every hour' : `Every ${n} hours`;
    case 'DAILY': return every('day');
    case 'WEEKLY': {
      const is = (w) => days.join(' ') === w, on = days.length === 1 ? name(days[0], 'long') : `${days.slice(0, -1).map((d) => name(d, 'short')).join(', ')} and ${name(days[days.length - 1], 'short')}`;
      if (n > 1) return days.length === 1 && n === 2 ? `Every other ${on}` : `${every('week')} on ${on}`;
      return is('MO TU WE TH FR') ? 'Monday to Friday' : is('SA SU') ? 'Every weekend' : days.length === 7 ? 'Every day' : days.length === 1 ? `Every ${on}` : on;
    }
    case 'MONTHLY': return `${every('month')} on ${place()}`;
    case 'YEARLY': { const d = new Date(2024, r.BYMONTH - 1, r.BYMONTHDAY || 1); return `${every('year')} on ${days.length ? `${place()} of ${d.toLocaleDateString([], { month: 'long' })}` : d.toLocaleDateString([], { month: 'long', day: 'numeric' })}`; }
    default: return '';
  }
}
function homeWhen(t, rule) {
  const d = new Date(t), again = homeRepeat(rule), clock = (x) => x.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' }), days = (x) => Math.round((new Date(x).setHours(0, 0, 0, 0) - new Date().setHours(0, 0, 0, 0)) / 86400000);
  const date = (x) => days(x) === 0 ? 'Today' : days(x) === 1 ? 'Tomorrow' : x.toLocaleDateString([], { weekday: 'long', day: 'numeric', month: 'long' }), small = (s) => (/^To/.test(s) ? s.toLowerCase() : s);
  if (!again) return `${date(d)} at ${clock(d)}`;
  const hours = /^FREQ=(HOUR|MINUTE)LY/.test(rule), [, y, m, day, h, min] = /UNTIL=(....)(..)(..)T(..)(..)/.exec(rule) || [], end = y && new Date(y, m - 1, day, h, min);
  // every Monday says itself which is the next; of all else it is told
  const next = /^FREQ=(DAILY|WEEKLY)(;BYDAY=..)?(;UNTIL.*)?$/.test(rule) ? '' : `, next: ${hours ? `${small(date(d))} at ${clock(d)}` : /^FREQ=WEEKLY;BYDAY/.test(rule) && days(d) > 1 ? d.toLocaleDateString([], { weekday: 'long' }) : small(date(d))}`;
  return `${again}${hours ? '' : ` at ${clock(d)}`}${next}${end ? `, until ${hours && days(end) === days(d) ? clock(end) : small(date(end))}` : ''}`;
}
// An alarm, a reminder or a routine: which, then what for, when, and how it comes again: what a date and a weekday can say.  Every few hours, the second
// and fourth Tuesday or an end are for the voice: each would be a field more, for few, and the list shows them all
function homePlan() {
  const two = (n) => String(n).padStart(2, '0'), local = (d) => `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())}T${two(d.getHours())}:${two(d.getMinutes())}`;
  const soon = new Date(Math.ceil(Date.now() / 3600000) * 3600000 + 3600000), days = new Set();
  let kind = 'alarm';
  const kinds = [['alarm', 'Wake me'], ['reminder', 'Remind me'], ['routine', 'Ask the AI']].map(([k, t]) => h('button', { type: 'button', onclick: () => { kind = k; paint(); } }, t));
  const what = h('textarea', { id: 'plan-text', rows: 2, maxlength: '300' }), time = h('input', { id: 'plan-time', type: 'time', value: '07:00' }), at = h('input', { id: 'plan-at', type: 'datetime-local', value: local(soon) });
  const week = WEEK.map((d) => h('button', { type: 'button', 'aria-label': homeDay(d).toLocaleDateString([], { weekday: 'long' }), onclick: () => { if (!days.delete(d)) days.add(d); paint(); } }, homeDay(d).toLocaleDateString([], { weekday: 'narrow' })));
  const text = dirField('plan-text', 'What should happen?', what), timeField = dirField('plan-time', 'When', time), atField = dirField('plan-at', 'When', at), says = h('p', { class: 'help', role: 'status' }), weekly = h('div', { class: 'plan-days' }, week);
  // the first time: an alarm has a time of day alone, and the next one is meant
  const first = () => { if (kind !== 'alarm') return at.value.slice(0, 16); const d = new Date(), [hour, min] = time.value.split(':'); d.setHours(hour, min, 0, 0); if (d <= new Date()) d.setDate(d.getDate() + 1); return local(d); };
  // how it comes again: on the days that are pressed, or, for what has a date, as that date says
  const how = h('select', { id: 'plan-how', class: 'plan-how', onchange: () => { if (['week', 'other'].includes(how.value) && !days.size) days.add(WEEK[(new Date(first()).getDay() + 6) % 7]); paint(); } });
  const rules = () => {
    const d = new Date(first()), n = Math.ceil(d.getDate() / 7), on = WEEK.filter((x) => days.has(x)).join(',');
    return { once: 'once', week: on ? `FREQ=WEEKLY;BYDAY=${on}` : 'once', other: on ? `FREQ=WEEKLY;INTERVAL=2;BYDAY=${on}` : 'once', ...(kind === 'alarm' || isNaN(d) ? {} : { date: `FREQ=MONTHLY;BYMONTHDAY=${d.getDate()}`, nth: `FREQ=MONTHLY;BYDAY=${n > 4 ? -1 : n}${WEEK[(d.getDay() + 6) % 7]}`, year: `FREQ=YEARLY;BYMONTH=${d.getMonth() + 1};BYMONTHDAY=${d.getDate()}` }) };
  };
  const paint = () => {
    const alarm = kind === 'alarm', all = rules(), was = all[how.value] ? how.value : 'once', pressed = ['week', 'other'].includes(was);
    how.replaceChildren(...Object.entries(all).map(([k, rule]) => h('option', { value: k }, { once: 'Just once', week: 'Every week on', other: 'Every other week on' }[k] || homeRepeat(rule)))); how.value = was; weekly.classList.toggle('hidden', !pressed);
    kinds.forEach((b, i) => { const is = ['alarm', 'reminder', 'routine'][i] === kind; b.classList.toggle('on', is); b.setAttribute('aria-pressed', is); });
    week.forEach((b, i) => { const is = days.has(WEEK[i]); b.classList.toggle('on', is); b.setAttribute('aria-pressed', is); });
    text.classList.toggle('hidden', alarm); timeField.classList.toggle('hidden', !alarm); atField.classList.toggle('hidden', alarm);
    text.querySelector('label').textContent = kind === 'routine' ? 'What should it do?' : 'What should the Echo say?';
    what.placeholder = kind === 'routine' ? 'Tell me the weather and play CBC Radio One' : 'Take the bins out';
    const when = all[was] !== 'once' ? homeRepeat(all[was]) : alarm && time.value ? (first().slice(0, 10) === local(new Date()).slice(0, 10) ? 'Today' : 'Tomorrow') : 'Once';
    says.textContent = alarm ? `${when}. It rings until you say “stop” or press the button, for an hour at most.` : pressed ? `${when}.` : '';
  };
  time.oninput = at.oninput = paint;
  const f = dirForm('Plan something', async () => {
    const alarm = kind === 'alarm';
    if (!alarm && !what.value.trim()) return dirBad(what, 'Say what should happen');
    if (!(alarm ? time : at).value) return dirBad(alarm ? time : at, 'Say when');
    await dirPost(`plan ${JSON.stringify({ text: what.value.replace(/\s+/g, ' ').trim(), at: first(), repeat: rules()[how.value], alarm, carry_out: kind === 'routine' })}`);
    toast(alarm ? 'The alarm is set' : 'Planned'); return null;
  });
  f.show(h('div', { class: 'seg plan-kind', role: 'group', 'aria-label': 'What to plan' }, kinds), text, timeField, atField,
    h('div', { class: 'field', role: 'group', 'aria-label': 'How often' }, h('label', { for: 'plan-how' }, 'How often'), how, weekly, says));
  paint(); kinds[0].focus();
}
// What is set at the other Echos: [{echo, timers} or {echo, why}], as of homeElseAt.  Asked apart from the rest, which must not wait for one that is off
let homeElse = [], homeElseAt = 0, homeElseBusy = false;
async function homeOthers() {
  if (homeElseBusy || curPage !== 'overview' || document.hidden || !(dir.known || homeElse.length)) return;
  homeElseBusy = true;
  try { homeElse = (await echo.call('GET', '/api/direct-timers')).json(); homeElseAt = Date.now(); directHomePaint(); } catch (e) { console.error(e); }
  homeElseBusy = false;
}
// A row for T, which an Echo told at the time AT, with BUTTONS
function homeTimer(t, at, buttons) {
  const signs = { timer: 'timer', alarm: 'alarm', reminder: 'bell', routine: 'refresh' }, clock = (x) => new Date(x).toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
  const end = at + t.left_s * 1000, timer = t.kind === 'timer', name = t.text ? big(t.text) + (timer ? ' timer' : '') : big(t.kind);
  const when = t.rings ? 'It rings now' : t.snoozed ? `Snoozed, rings again at ${clock(end)}` : timer ? `rings at ${clock(end)}` : homeWhen(end, t.repeat) + (t.with ? `, with ${t.with}` : '');
  return h('div', { class: `row info home-timer${t.rings ? ' rings' : ''}`, 'data-end': String(end) }, h('span', { class: 'home-kind' }, icon(signs[t.kind])), h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, name),
    h('div', { class: 'row-val' }, timer ? h('span', { class: 'home-left', 'data-end': String(end) }, homeLeft((end - Date.now()) / 1000)) : null, h('span', { class: 'row-val-sub' }, when))),
    buttons ? h('div', { class: 'ctl btns' }, buttons) : null);
}
function homeTimers() {
  const doIt = async (body, done) => { try { await dirPost(body); toast(done); } catch (e) { toast(errText(e)); dirRefresh(); } };
  const sorted = (x) => [...x].sort((a, b) => a.left_s - b.left_s), list = sorted(dir.timers), away = homeElse.filter((x) => x.why || x.timers.length);
  return titled('Alarms, timers and reminders', ...list.map((t) => homeTimer(t, dirAt,
    t.rings ? [h('button', { class: 'small', 'data-k': 'snooze', onclick: () => doIt('ring snooze', 'It rings again in nine minutes') }, 'Snooze'), h('button', { class: 'small primary', 'data-k': 'stop', onclick: () => doIt('ring stop', 'Stopped') }, 'Stop')]
      : [t.kind === 'timer' ? h('button', { class: 'small', 'data-k': `more ${t.number}`, 'aria-label': `Five minutes more for the timer ${t.text}`, onclick: () => doIt(`plan {"kind":"timer","number":${t.number},"add_seconds":300}`, 'Five minutes more') }, '+5 min') : null,
        h('button', { class: 'small', 'data-k': `cancel ${t.number}`, 'aria-label': `Cancel the ${t.kind} ${t.text}`, onclick: () => doIt(`cancel ${t.number}`, `${big(t.kind)} cancelled`) }, 'Cancel')])), list.length ? null : h('div', { class: 'row info' }, h('p', { class: 'help' }, `Nothing is planned${away.length ? ' here' : ''}. Say “${homeWake()}, wake me at seven”, “set a timer for ten minutes”, “remind me at eight tomorrow to take the bins out” or “every weekday at seven, tell me the weather and play the news”.`)),
  away.map((x) => [h('div', { class: 'sub-head home-room' }, x.echo), x.why ? h('div', { class: 'row info' }, h('p', { class: 'help' }, `What is set there cannot be shown: ${x.why}.`)) : sorted(x.timers).map((t) => homeTimer(t, homeElseAt))]),
  h('div', { class: 'card-foot' }, h('button', { class: 'small', 'data-k': 'plan', onclick: homePlan }, 'Plan something…'), list.length > 1 ? h('button', { class: 'small', 'data-k': 'cancel 0', onclick: async () => { if (await ask({ title: 'Cancel all of them?', ok: 'Cancel them all', danger: true, body: [`All ${list.length} of them are gone then, alarms and those that repeat too.`] })) doIt('cancel 0', 'All cancelled'); } }, 'Cancel all…') : null));
}

function homeTry() {
  const w = homeWake(), talks = dir.routes.find((r) => r.live && r.live.on), named = dir.routes.slice(1).find((r) => r.names.length);
  const list = [['what is the time in Tokyo?', 'any question'], ['set a pasta timer for nine minutes', 'then: “how long is left?”'], ['wake me at seven', 'then: “snooze” or “stop”'], ['every morning at seven, tell me the weather and play the news', 'a routine: the AI does it by itself'],
    ['put milk and eggs on the shopping list', 'then: “what is on it?”'], [dir.place ? 'do I need an umbrella tonight?' : 'what is the weather in Paris?', dir.place ? `for ${dir.place.split(',')[0]}` : 'or add your town on the AI page'],
    talks ? [`talk to ${talks.names[0] || talks.title}`, 'a conversation; “stop” ends it'] : named ? [`${named.names[0]}, why is the sky blue?`, `${named.title} answers this one`] : null].filter(Boolean);
  return titled('Try saying', h('ul', { class: 'home-say' }, list.map(([say, more]) => h('li', {}, h('b', {}, `“${w}, ${say}”`), h('span', {}, more)))));
}

function directHome(el) {
  ovTiles = null; homeSig = '';
  const top = h('div', { class: 'card home-now' }, h('div', { class: 'home-head' }, h('span', { class: 'home-ic' }), h('div', { class: 'grow' }, h('h3', {}, 'Looking…'), h('p', {}, 'Asking the Echo how it is.'))));
  homeBox = { now: h('div', {}, top), timers: h('div', { id: 'home-timers' }, titled('Alarms, timers and reminders', h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…')))), lists: h('div', {}), say: h('div', {}), tiles: h('div', { class: 'tiles' }) };
  ovEchos = h('div', { class: 'card hidden' });
  // two columns of their own, not flow(): a card that grows by a line must not send the others across
  el.append(h('div', { class: 'home' }, h('div', {}, homeBox.now, homeBox.timers), h('div', {}, titled('Quick controls',
    overviewRow('volume', 'Volume', () => (settingValue('separate_volumes') ? 'The music volume; the others are on the Sound page' : 'Everything the Echo plays')),
    overviewRow('mute', 'Mute', 'Stops listening for the wake word'),
    overviewRow('wake_sound', 'Wake sound', () => ({ off: 'No tone when the Echo starts listening', auto: 'A tone only when you pause after the wake word' })[settingValue('wake_sound')] || 'A tone when the Echo starts listening')),
  homeBox.lists, homeBox.say, ovEchos)), homeBox.tiles);
  if (!homeTick) homeTick = setInterval(() => {
    if (curPage !== 'overview' || document.hidden) return;
    let over = false;
    for (const e of document.querySelectorAll('.home-left')) e.textContent = homeLeft((e.dataset.end - Date.now()) / 1000);
    for (const e of document.querySelectorAll('.home-timer:not(.rings)')) if (e.dataset.end <= Date.now()) over = true;
    if (over && !homeAsked) { homeAsked = true; dirRefresh(); }
  }, 1000);
  directHomePaint();
  if (!dir) dirRefresh();
}

function directHomePaint() {
  if (!homeBox || !state || !state.direct) return;
  const tile = (ic, name, value, sub, href) => h(href ? 'a' : 'div', { class: 'tile', href: href || null, 'data-k': name }, h('span', { class: 'tile-l' }, h('span', { class: 'tile-ic' }, icon(ic)), name), h('span', { class: 'tile-v' }, value), sub ? h('span', { class: 'tile-s' }, sub) : null);
  const w = state.wifi, d = state.diag, used = (dir && dir.usage) || [], sum = (k) => used.reduce((a, x) => a + x[k], 0), n = (v, what) => `${v.toLocaleString()} ${what}${v === 1 ? '' : 's'}`;
  const asked = sum('questions'), talked = Math.round(sum('live_s') / 60);
  keepFocus(homeBox.tiles, () => homeBox.tiles.replaceChildren(...[
    tile('wifi', 'Wi-Fi', w && w.ssid ? w.ssid : 'Not known yet', (w && w.ip) || location.hostname, '#/system/wifi'),
    tile('sliders', 'Software', state.device.version, updNew() ? `Version ${dir.update.latest} is ready` : settingValue('online_updates') === 'off' ? 'It does not look for new versions' : 'Looks for new versions by itself', '#/system/online_updates'),
    used.length ? tile('talk', 'This month', [asked || !talked ? n(asked, 'question') : null, talked ? `${n(talked, 'minute')} live` : null].filter(Boolean).join(', '), used.length > 1 ? used.map((x) => `${x.name} ${[x.questions || null, x.live_s >= 30 ? `${Math.round(x.live_s / 60)} min` : null].filter(Boolean).join(' + ')}`).join(' · ') : used[0].name, '#/ai') : null].filter(Boolean)));
  if (homeLoad) homeLoad.textContent = [d.cpu !== null ? `${d.cpu} % busy` : null, d.soc_temp !== null ? `${Math.round(d.soc_temp)} °C` : null].filter(Boolean).join(' · ') || 'Not known';
  ovEchos.classList.toggle('hidden', !others.size);
  if (others.size) keepFocus(ovEchos, drawOvEchos);
  if (!dir) return;
  const due = (list, at) => list.map((t) => [t.number, t.text, t.rings, t.snoozed, Math.round((at / 1000 + t.left_s) / 5)]);
  // drawn anew only when it says something else: nothing moves under the hand, and a screen reader is not told twice
  const sig = JSON.stringify([dir.routes, dir.listen, dir.speak, dir.hears, dir.speaks, dir.wish, dir.place, dir.wake, dir.update, dir.trouble && [dir.trouble.who, dir.trouble.what, dirAgo(dir.trouble.ago_s)],
    due(dir.timers, dirAt), homeElse.map((x) => [x.echo, x.why, x.timers && due(x.timers, homeElseAt)]), dir.lists, homeMonth(), settingValue('mute'), state.clock && state.clock.warn, searchAsks(), updAsks()]);
  if (sig === homeSig) return;
  homeSig = sig; homeAsked = false;
  for (const [box, draw] of [[homeBox.now, homeStatus], [homeBox.timers, homeTimers], [homeBox.lists, homeLists], [homeBox.say, () => (homeMissing().length ? '' : homeTry())]]) keepFocus(box, () => box.replaceChildren(draw()));
}

// How hard the Echo works, on the System page
let homeLoad = null;
function loadRow() { homeLoad = h('div', { class: 'row-val' }); return infoRow('Processor', 'How busy it is, and how warm', null, null, null, homeLoad); }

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
  let token;
  try { token = await dirSecret('pairing', 'pairing'); } catch (e) { toast(errText(e)); return; }
  dirCopy('Pair with Music Assistant', [[null, token]], 'Copy this and paste it where Music Assistant asks for the pairing token.');
}
