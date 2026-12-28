// The AI page's card "Connections" (direct_mcp.c): outside services whose tools the AIs may use, such as Home Assistant's for
// lights and music.  They come with GET /api/direct ("connections"), a token only as whether there is one.  A change sends
// them alone (POST "save" with nothing but "connections": the Echo leaves its other settings as they are); a token that was
// not typed again is named by the connection that has it ("keep"), and the Echo refuses that for another address.

const connShown = new Set();                                // the addresses whose tools are unfolded
let connBusy = null;

const CONN_TROUBLE = { ...Object.fromEntries(Object.entries(DIR_TROUBLE).map(([k, t]) => [k, `It ${t[1]}`])), key: 'The token was not accepted', address: 'Nothing of this kind is at this address' };
const connAll = (d = dir) => (d && d.connections) || [];
const connSame = (a, b) => a.replace(/\/+$/, '') === b.replace(/\/+$/, '');
const connIsHa = (url) => /\/api\/mcp(\/|$)/.test(url);
const connIsHeld = (url) => url.startsWith('held:');        // a program that connected itself and comes to the Echo (direct_held.c): it has no address
// What the Echo does itself: Home Assistant's own way of it only confuses an AI.  Off at first, its switches are there
const CONN_HA_OFF = ['HassCancelAllTimers', 'GetDateTime'];
const connOwn = (name) => name.replace(/^.*__(?=.)/, '');    // as mcp_own_name: without the "intent__" of a later Home Assistant.  What is off is off by that name, whatever stands before it
// Web search: Exa's MCP server, whose search and reading need no key, up to a limit of theirs (https://exa.ai/docs/get-started/exa-mcp)
const CONN_SEARCH = 'https://mcp.exa.ai/mcp';
const connCount = (n) => `${n} tool${n === 1 ? '' : 's'}`;
const connConfig = (d = dir) => connAll(d).map((c, i) => ({ title: c.title, url: c.url, on: c.on, off: [...c.off], keep: `connection-${i}` }));

const connCard = directCard({
  id: 'connect', title: 'Connections', group: 'does', order: 10, open: false, of: () => [dir.direct, dir.connections, dir.calendars, dir.certs],
  summary: () => {
    if (!dir) return '';
    const on = connAll().filter((c) => c.on), bad = on.filter((c) => c.reads && !c.up);
    bad.push(...dir.calendars.filter((c) => c.said)); on.push(...dir.calendars);
    return bad.length ? `${bad.map((c) => c.title).join(', ')}: no answer` : on.length ? on.map((c) => c.title).join(', ') : 'Lights, web search, calendars';
  },
  render: (el) => {
    if (!dir) { el.append(h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…'))); return; }
    const all = connAll(), ha = all.some((c) => connIsHa(c.url));
    el.append(...[
      h('div', { class: 'row info' }, h('p', { class: 'help' }, 'The Echo stays the brain, a connected service lends it hands: with Home Assistant you can say “Turn off the lights in the kitchen”. ',
        'What such a service answers goes to the AI you asked, like your question does.', dir.direct ? '' : ' Used when the Echo answers directly.')),
      ...all.flatMap(connRow), ...dir.calendars.map(connCalendar),
      h('div', { class: 'card-foot' }, ...(all.length < 4 ? [ha ? null : h('button', { class: all.length ? '' : 'primary', onclick: () => connHaForm() }, 'Connect Home Assistant…'),
        searchThere() ? null : h('button', { onclick: connSearch }, 'Add web search…')] : []),
        dir.calendars.length < 8 ? dirBtn('calendar', 'Add a calendar…', connCalendarForm) : null,
        all.length < 4 ? h('button', { onclick: () => connForm() }, 'Add another service…') : null),
    ].filter(Boolean));
  },
});

function connRow(c, i) {
  const at = dir, given = c.tools.filter((t) => t.given).length, open = connShown.has(c.url);
  const how = c.busy ? { what: 'trying' } : c.reads && { what: c.up ? 'none' : c.what, ms: c.ms };
  const tools = c.tools.length ? h('button', { class: 'link', id: `conn-tools-${i}`, 'data-k': `conn tools ${i}`, 'aria-expanded': String(open), 'aria-label': `The tools of ${c.title}`, onclick: () => { if (open) connShown.delete(c.url); else connShown.add(c.url); connCard.redraw(); } }, open ? 'Hide the tools' : c.on ? `${connCount(given)} in use` : connCount(c.tools.length)) : null;
  const on = h('input', { type: 'checkbox', id: `conn-on-${i}`, role: 'switch', 'aria-label': `Use ${c.title}` });
  on.checked = c.on; on.onchange = () => connChange((l) => { l[i].on = on.checked; }, `${c.title} ${on.checked ? 'on' : 'off'}`, at);
  return [h('div', { class: 'row info', ...(c.on ? dirTells(`conn ${c.url}`, c.title, how && { ...how, said: c.said }) : {}) },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, c.title), c.on ? dirBadge(how) : h('span', { class: 'badge' }, 'Off')), h('div', { class: 'row-val' }, h('span', { class: 'row-val-sub' }, connIsHeld(c.url) ? 'A program that connected itself' : c.url), tools), connResult(c)),
    h('div', { class: 'ctl btns' }, dirUntrusted(how) && certBtn(`conn test ${i}`, c.url) || h('button', { id: `conn-test-${i}`, 'data-k': `conn test ${i}`, 'aria-disabled': c.busy ? 'true' : null, 'aria-label': `Test ${c.title}`, onclick: () => connTest(i) }, 'Test'),
      connIsHeld(c.url) ? null : h('button', { id: `conn-change-${i}`, 'data-k': `conn change ${i}`, 'aria-label': `Change ${c.title}`, onclick: () => (connIsHa(c.url) ? connHaForm : connForm)(i) }, 'Change…'), h('label', { class: 'switch' }, on, h('span'))))]
    .concat(open ? connTools(c, i) : []);
}
// What came of the last look at it: the reason in words, and what to do
function connResult(c) {
  if (c.busy || !c.reads) return null;
  if (c.up) return c.left_out ? h('p', { class: 'help' }, `${connCount(c.left_out)} left out because no AI would take ${c.left_out === 1 ? 'it' : 'them'}`) : null;
  const cert = dirUntrusted(c) && certSays(c.url); if (cert) return cert;
  const ha = connIsHa(c.url), todo = !ha ? '' : c.what === 'address' ? 'In Home Assistant, open Settings, System, AI and press Enable at Model Context Protocol.'
    : c.what === 'key' ? 'Make a new token in Home Assistant and put it in with Change.' : c.what === 'unreachable' ? 'Is Home Assistant on, and is this its address?' : '';
  return h('p', { class: 'help dir-test bad' }, h('b', {}, CONN_TROUBLE[c.what] || c.what), c.said ? `: ${c.said}` : '', todo ? h('span', {}, h('br', {}), todo) : null);
}
function connTools(c, i) {
  const at = dir, over = c.on && c.tools.some((t) => !t.off && !t.given);
  return [over ? h('div', { class: 'row info' }, h('p', { class: 'help' }, 'There are more tools than an AI is told of at once: every question gets slower and dearer with each. Switch off what you do not need, and others take its place.')) : null,
    ...c.tools.map((t, k) => {
      const s = h('input', { type: 'checkbox', id: `conn-tool-${i}-${k}`, role: 'switch', 'aria-label': `Allow ${t.name}` });
      s.checked = !t.off;
      s.onchange = () => connChange((l) => { l[i].off = s.checked ? l[i].off.filter((x) => connOwn(x) !== connOwn(t.name)) : [...l[i].off, t.name]; }, `${t.name} ${s.checked ? 'on' : 'off'}`, at);
      return h('div', { class: 'row info conn-tool' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('span', {}, t.name), c.on && !t.off && !t.given ? h('span', { class: 'badge' }, 'Left out') : null), t.about ? h('p', { class: 'help' }, t.about) : null),
        h('div', { class: 'ctl' }, h('label', { class: 'switch' }, s, h('span'))));
    })].filter(Boolean);
}

async function connSave(list, done, at) {
  if (enc.encode(JSON.stringify(list)).length > 7800) throw new Error('that is more than the Echo takes: fewer tools switched off one by one');
  await dirSave({ rev: at.rev, connections: list }, done);
  connCard.redraw();
}
async function connChange(fn, done, at = dir) {
  const l = connConfig(at); fn(l);
  try { await connSave(l, done, at); } catch (e) { dirSorry(e); }
  connCard.redraw();
}
// Its list of tools now; looked for until it is there (the Echo gives up after some seconds)
async function connTest(i) {
  const url = connAll()[i].url;
  // (a new one, or one just changed, is being read already)
  try { if (!connAll()[i].busy) await dirPost(`test connection-${i}`); connCard.redraw(); } catch (e) { toast(errText(e)); return; }
  clearTimeout(connBusy);
  const look = async () => {
    if (curPage !== 'ai') return;
    try { dirTake(await echo.call('GET', '/api/direct')); } catch (e) { /* the next look */ }
    const c = connAll().find((x) => x.url === url);
    if (c && c.busy) { connBusy = setTimeout(look, 500); return; }
    connCard.redraw();
  };
  connBusy = setTimeout(look, 300);
}

// I: the connection it changes, undefined for a new one.  ENTRY: () => { title, url } or words for what is wrong
function connDialog(title, i, key, entry, done) {
  const old = connAll()[i], began = dir, where = (at) => (old ? connAll(at).findIndex((c) => connSame(c.url, old.url)) : -1);
  return dirForm(title, async (at) => {
    const e = entry(), k = key.value.trim();
    if (typeof e === 'string') return e;
    if (dirKeyBad(k)) return dirBad(key, dirKeyBad(k).replace('a key', 'a token').replace('no key', 'no token'));
    const same = old && old.has_key && connSame(old.url, e.url);
    if (!k && connIsHa(e.url) && !same) return dirBad(key, old ? 'A new address needs its token again.' : 'It needs a token.');
    const m = where(at);
    if (connAll(at).some((c, n) => n !== m && connSame(c.url, e.url))) return 'This address is connected already.';
    const l = connConfig(at), c = { ...(m >= 0 ? l[m] : { on: true, off: connIsHa(e.url) ? [...CONN_HA_OFF] : [] }), ...e };
    if (k || !same) delete c.keep;
    if (k) c.key = k;
    if (m >= 0) l[m] = c; else l.push(c);
    await connSave(l, `${c.title} saved`, at);
    connTest(m >= 0 ? m : l.length - 1);
    return null;
  }, (at) => { const c = connAll(at)[where(at)]; return old ? c && [c.title, c.url, c.on, c.off] : null; }, old && { label: 'Remove…', do: async () => {
    if (await ask({ title: `Remove ${old.title}?`, ok: 'Remove', danger: true, body: ['Its address and its token go from the Echo, and the AIs can no longer use it.'] })) connChange((l) => l.splice(i, 1), `${old.title} removed`, began);
  } });
}
const connKeyInput = (old) => dirInput('conn-key', '', { type: 'password', placeholder: old && old.has_key ? 'Leave empty to keep the one the Echo has' : '' });

const SEARCH_ASK = 'Let the AIs search the web?', SEARCH_SAYS = 'When an AI looks something up, its search words go to Exa, a search company in the United States, which may keep them and use them to improve its service.';
const searchThere = () => connAll().some((c) => connSame(c.url, CONN_SEARCH));
async function connSearch() {
  const at = dir;
  if (await ask({ title: SEARCH_ASK, ok: 'Add web search', body: [SEARCH_SAYS,
    'It costs nothing and needs no key, but Exa limits how often. If that is not enough, put in a key of your own as its token, with Change.'] })) await searchAdd(at);
}
async function searchAdd(at) {
  await connChange((l) => l.push({ title: 'Web search', url: CONN_SEARCH, on: true, off: [] }), 'Web search added', at);
  const i = connAll().findIndex((c) => connSame(c.url, CONN_SEARCH)); if (i >= 0) connTest(i);
}
// The same as a part of the first setup: the Overview asks once the Echo answers.  "search-ask" is true from the first AI on (dirAiForm) until the
// answer, then false; an Echo that was set up before has none, and is not asked
const searchAsks = () => store('search-ask') === true && !searchThere() && connAll().length < 4 && homeHow()[0] === 'ok';
function searchFirst() { if (store('search-ask') !== false) store('search-ask', true); }
async function searchYes() { await searchAdd(dir); if (searchThere()) store('search-ask', false); directHomePaint(); }
function searchNo() { store('search-ask', false); directHomePaint(); toast('You can add it on the AI page, under Connections'); }

// Home Assistant, from the address a browser opens it with: device control alone (its other address can change Home Assistant itself)
function connHaUrl(text) {
  let u; const t = text.trim();
  try { u = new URL(/^[a-z]+:\/\//i.test(t) ? t : `http://${t}`); } catch (e) { return ''; }
  if (!/^https?:$/.test(u.protocol) || !u.hostname || u.username || u.password) return '';
  const port = u.port ? `:${u.port}` : u.protocol === 'http:' && !/:80(\/|$)/.test(t) ? ':8123' : '';
  return `${u.protocol}//${u.hostname}${port}${connIsHa(u.pathname) ? u.pathname : '/api/mcp/assist'}`;
}
function connHaForm(i) {
  const old = connAll()[i], url = dirInput('conn-url', old ? old.url.replace(/\/api\/mcp\/assist$/, '') : '', { placeholder: 'http://192.168.1.20:8123' }), key = connKeyInput(old);
  const f = connDialog('Home Assistant', i, key, () => { const u = connHaUrl(url.value); return u ? { title: old ? old.title : 'Home Assistant', url: u } : dirBad(url, 'That is not an address. It looks like http://192.168.1.20:8123'); });
  const li = (...x) => h('li', {}, ...x), b = (x) => h('b', {}, x);
  f.show(dirField('conn-url', 'Address', url, 'As you open Home Assistant in a browser at home.'),
    dirField('conn-key', 'Token', key, 'A password made for the Echo alone. It is sent sealed, never shown again, and goes to this address only.'),
    h('div', { class: 'field help' }, b('In Home Assistant'), h('ol', { class: 'conn-steps' },
      li('Switch on its door for AIs: ', b('Settings'), ', ', b('System'), ', ', b('AI'), ', and press ', b('Enable'), ' at Model Context Protocol. Older versions: ', b('Settings'), ', ', b('Devices & services'), ', ', b('Add integration'), ', Model Context Protocol Server.'),
      li('Make the token: click your name at the bottom left, then ', b('Security'), ', and at the end of the page ', b('Create token'), '. Copy it at once: it is shown only this time. A user of its own, without administrator rights, is the safest.'),
      li('Choose what the Echo may control: ', b('Settings'), ', ', b('Voice assistants'), ', ', b('Expose'), '.'))));
  (old ? key : url).focus();
}
function connForm(i) {
  const old = connAll()[i], title = dirInput('conn-title', old ? old.title : '', { maxlength: '60' }), url = dirInput('conn-url', old ? old.url : '', { placeholder: 'http://192.168.1.20:8000/mcp' }), key = connKeyInput(old);
  const f = connDialog(old ? `Change ${old.title}` : 'Add a service', i, key, () => {
    const t = title.value.trim(), u = url.value.trim();
    if (!t) return dirBad(title, 'Give it a title.');
    if (dirUrlBad(u)) return dirBad(url, dirUrlBad(u));
    return { title: t, url: u };
  });
  f.show(h('p', { class: 'help' }, 'Any service with an MCP server that is reached by an address (Streamable HTTP). Its tools can do what the service lets them: connect only ones you trust.'),
    dirField('conn-title', 'Title', title, 'What it is, in a word or two. The AIs read it.'),
    dirField('conn-url', 'Address', url, 'Usually ending in /mcp. Plain http:// only for a server in your own network.'),
    dirField('conn-key', 'Token', key, 'If the service wants one. It is sent sealed, never shown again, and goes to this address only.'));
  title.focus();
}

// ---------------------------------------------------------------- calendars (direct_calendar.c): read by the Echo itself, from their secret address

function connCalendar(c) {
  const look = c.said ? certBtn(`cert ${c.title}`, c.goes_to) : null;
  return h('div', { class: `row info${look ? '' : ' beside'}` },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, c.title), h('div', { class: 'row-val' }, 'Calendar, read only', h('span', { class: 'row-val-sub' }, c.host)),
      c.said ? certSays(c.goes_to) || h('p', { class: 'help dir-test bad' }, h('b', {}, 'Not read the last time'), `: ${c.said}`) : null),
    h('div', { class: 'ctl btns' }, look, dirBtn(`calendar ${c.title}`, 'Remove…', async () => {
      if (!await ask({ title: `Remove ${c.title}?`, ok: 'Remove', danger: true, body: ['Its address goes from the Echo, and the AIs can no longer look into it. The calendar itself stays as it is.'] })) return;
      try { await dirPost(`calendar remove ${c.title}`); toast(`${c.title} removed`); } catch (e) { toast(errText(e)); dirRefresh(); }
    }, { 'aria-label': `Remove ${c.title}` })));
}
function connCalendarForm() {
  const title = dirInput('cal-title', dir.calendars.length ? '' : 'Calendar', { maxlength: '60' }), url = dirInput('cal-url', '', { type: 'password', placeholder: 'https://…/basic.ics' });
  const step = (where, ...x) => h('li', {}, h('b', {}, where), ': ', ...x);
  const f = dirForm('Add a calendar', async () => {
    const t = title.value.trim(), u = url.value.trim();
    if (!t) return dirBad(title, 'Give it a title.');
    if (!/^(https?|webcal):\/\/\S+$/i.test(u)) return dirBad(url, 'That is not an address: it starts with https://');
    try { await dirPost((ctr) => `calendar add ${hex(seal2(echo.k, ctr, enc.encode(JSON.stringify({ title: t, url: u })), 'hassmic seal 2'))}`); } catch (e) {
      await dirRefresh(); const c = certOf(u.replace(/^webcal:/i, 'https:')); if (!c) throw e;
      return ['The Echo cannot check the certificate of this server. ', h('button', { type: 'button', class: 'dir-load', onclick: async () => { if (await certLook(c)) url.form.requestSubmit(); } }, 'Look at it…')];
    }
    toast(`${t} added`); return null;
  });
  f.show(dirField('cal-title', 'Title', title, 'Whose or what it is. The AIs read it.'),
    dirField('cal-url', 'Secret address', url, 'Whoever has it can read the calendar, so it is sent sealed and never shown again. The AIs can look into the calendar, not change it.'),
    h('div', { class: 'field help' }, h('b', {}, 'Where to find it, on a computer'), h('ul', { class: 'conn-steps' },
      step('Google', 'open calendar.google.com, then Settings, click the calendar on the left, Integrate calendar, and copy “Secret address in iCal format”. A school or company may have switched it off.'),
      step('Outlook', 'open outlook.com, then Settings, Calendar, Shared calendars. Choose it under “Publish a calendar”, press Publish and copy the ICS link.'),
      step('iCloud', 'open icloud.com/calendar, then the button beside the calendar’s name, switch on Public Calendar and press Copy.'))));
  (title.value ? url : title).focus();
}

// ---------------------------------------------------------------- the other way round: programs that use the Echo (direct_serve.c)

const serveRow = () => h('div', { class: 'row info', id: 'dir-card-serve' },
  h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Other programs'), dir.serves ? h('div', { class: 'row-val' }, 'On, for whoever has the token', h('span', { class: 'row-val-sub' }, serveAt())) : null,
    h('p', { class: 'help' }, 'Let an automation have the Echo say “the washing machine is done”, set a timer or play the radio. It never gets the microphones. ', serveHow())),
  h('div', { class: 'ctl btns' }, dir.serves ? [dirBtn('serve new', 'New token…', () => serveOn(true)), dirBtn('serve off', 'Switch off', serveOff)] : dirBtn('serve on', 'Switch on…', () => serveOn(false))));
const serveHow = () => h('a', { href: 'https://github.com/rafaeljabbour/echo-direct/blob/main/docs/direct.md#from-an-automation', target: '_blank', rel: 'noopener' }, 'How to do it from Home Assistant, Node-RED or a script');
const echoAt = () => `${(state.wifi && state.wifi.ip) || location.hostname}:${location.port || 80}`;
const serveAt = () => `http://${echoAt()}/mcp`;
async function serveOn(again) {
  const yes = await ask(again ? { title: 'Make a new token?', ok: 'New token', body: ['Programs that have the old one cannot use the Echo any more until you give them the new one.'] }
    : { title: 'Let other programs use this Echo?', ok: 'Switch on', body: ['You get a token to put into the program. Whoever has it can make the Echo speak, plan things for its AIs to do, and read its senses.', 'The token goes over your network unencrypted, so use this at home only.'] });
  if (!yes) return;
  let token;
  try { token = await dirSecret('serve on', 'token'); } catch (e) { toast(errText(e)); return; }
  dirRefresh();
  dirCopy('Connect a program', [['For Claude Code, in a terminal', `claude mcp add --transport http echo ${serveAt()} --header "Authorization: Bearer ${token}"`], ['Address, for other programs', serveAt()], ['Token (as “Bearer” authorization)', token]],
    'Copy what you need now: the token is not shown again.', serveHow());
}
async function serveOff() {
  try { await dirPost('serve off'); toast('Other programs cannot use the Echo any more'); } catch (e) { toast(errText(e)); }
}

// ---------------------------------------------------------------- a coding agent on a computer (desk/): its program connects itself, and comes to the Echo for what is asked of it

const agentHow = () => h('a', { href: 'https://github.com/rafaeljabbour/echo-direct/blob/main/docs/wiki/Coding-agents.md', target: '_blank', rel: 'noopener' }, 'What it can do');
const agentNames = 'Claude Code, Codex or OpenCode';      // those of the table in desk/desk.py (tests/unit/desk_test.py)
// What is pasted on the computer, [where, the line]: it fetches the program of this Echo's own version (SRC) and runs it with a code that works once
const agentLines = (src, at, code) => [
  ['On Windows, in PowerShell', `powershell -NoProfile -c "& ([scriptblock]::Create((irm ${src}/desk/connect.ps1))) ${src} ${at} ${code}"`],
  ['On macOS or Linux, in a terminal', `curl -fsSL ${src}/desk/connect.sh | sh -s -- ${src} ${at} ${code}`]];
const agentRow = () => { const all = dir.programs || [], here = all.filter((n) => dir.there.includes(n)), away = all.filter((n) => !here.includes(n)), old = dir.old || [], src = dir.update.source; return h('div', { class: 'row info', id: 'dir-card-agents' },
  h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Coding agents'),
    all.length ? h('div', { class: 'row-val' }, [here.length ? `Connected: ${here.join(', ')}` : '', away.length ? `Off or away now: ${away.join(', ')}` : ''].filter(Boolean).join('. ')) : null,
    old.length && src ? h('p', { class: 'help' }, `The program on ${old.join(' and ')} is older than this Echo and does not update itself. Press “Connect another…” and paste the line there once more.`) : null,
    h('p', { class: 'help' }, `${agentNames} on your computer asks in this room when it needs you, says when it is done, and takes a task by voice. `, agentHow(),
      src ? null : ' This Echo runs a version that is not published, so it has no line to connect one.')),
  h('div', { class: 'ctl btns' }, all.map((name) => dirBtn(`agent off ${name}`, all.length > 1 ? `Disconnect ${name}…` : 'Disconnect…', () => agentOff(name), { 'aria-label': `Disconnect ${name}` })),
    src ? dirBtn('agent on', all.length ? 'Connect another…' : 'Connect a coding agent…', agentOn) : null)); };
const agentNext = 'Now start your coding agent there anew, then say: “Alexa, what are my agents doing?” The Echo speaks up by itself once you have been away from the computer for a minute.';
// The way does not end at the first answer: the Overview asks this too, after the other questions, until a computer was connected or somebody said no in this browser
function agentAsks() {
  if ((dir.programs || []).length && !store('agents-no')) store('agents-no', true);
  return !!dir.update.source && !store('agents-no') && !searchAsks() && !updAsks() && homeHow()[0] === 'ok';
}
function agentNo() { store('agents-no', true); directHomePaint(); toast('You can do it on the AI page, under Coding agents'); }
async function agentOn() {
  let code, m, here = !matchMedia('(pointer: coarse)').matches, n = /Mac|iPhone|iPad|Linux|X11/.test(navigator.userAgent) && !/Android/.test(navigator.userAgent) ? 1 : 0;
  const had = dir.joined, status = h('p', { class: 'help dir-test', role: 'status' }, 'Waiting for the computer…'), other = (text, does) => h('p', { class: 'help' }, h('button', { type: 'button', class: 'small', onclick: () => { does(); show(); } }, text));
  const show = async () => {          // one line at a time: that of the system this page is seen on, and the other one a click away.  A phone has no use for either, and is told where to go
    if (here && !code) try { code = await dirSecret('serve code', 'code'); } catch (e) { here = false; toast(errText(e)); return; }
    if (m) m.dlg.close();
    if (!here) {
      m = dirCopy('Connect a coding agent', [['This page’s address', `http://${echoAt()}`]], 'This takes a computer: the one where your coding agent runs. Open this page there, then press Connect on its AI page, under Coding agents.');
      m.body.append(status, other('Show the line here', () => { here = true; })); return;
    }
    m = dirCopy('Connect a coding agent', [agentLines(dir.update.source, echoAt(), code)[n]], 'Paste this line into a terminal on the computer where your coding agent runs. It shows what it adds to the agent’s settings and asks before it changes anything.');
    m.body.append(status, h('p', { class: 'help' }, 'The line works once, within ten minutes. After it the computer can make this Echo speak, and the AIs here can hand it tasks: “Other programs” is switched on for that.'),
      other(n ? 'Show the line for Windows' : 'Show the line for macOS or Linux', () => { n = 1 - n; }));
  };
  await show();
  while (m && m.dlg.open) {
    await new Promise((f) => setTimeout(f, 2000)); await dirRefresh();
    if (dir.joined === had) continue;            // (the same computer again counts too)
    const name = dir.programs[dir.programs.length - 1]; status.className = 'help dir-test ok'; status.replaceChildren(h('b', {}, `Connected: ${name}. `), agentNext); toast(`${name} is connected`);
    status.scrollIntoView({ block: 'nearest' });
    return;
  }
}
async function agentOff(name) {
  if (!await ask({ title: `Disconnect ${name}?`, ok: 'Disconnect', danger: true, body: ['Its agents no longer speak or ask here, and the AIs can hand it no tasks. Nothing changes on the computer itself: “desk remove” there takes it out of the coding agent’s settings.'] })) return;
  try { await dirPost(`serve forget ${name}`); toast(`${name} disconnected`); } catch (e) { toast(errText(e)); dirRefresh(); }
}
