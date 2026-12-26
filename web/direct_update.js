// New versions of the Echo's own software in direct mode (src/hassmic/update.c): the page looks and installs, as Home Assistant's
// "Firmware" entity does otherwise.  What is known comes with GET /api/direct ("update"); the channel is the ordinary setting
// "Online updates" on the System page, and all this is under its row there.  The page itself loads again once the new version runs (app.js load)

const updOn = () => !!(dir && dir.update && dir.update.channel !== 'off');
const updNew = () => updOn() && dir.update.newer;
const updBtn = (k, text, more) => dirBtn(k, text, updInstall, more);

async function updAsk(what) { try { await dirPost(`update ${what}`); if (what === 'look') toast('Looking. It takes a few seconds.'); } catch (e) { toast(errText(e)); } }
async function updInstall() {
  const u = dir.update;
  if (await ask({ title: `Install version ${u.latest}?`, ok: 'Install', body: ['The Echo downloads it, checks that it is genuine and starts again. It does not answer for about a minute. Your settings stay.',
    'If the new version does not start, the Echo goes back to this one by itself.'] })) updAsk('install');
}
// An Echo looks for them as it comes (update.c).  One from before that is off, and nobody can tell whether somebody wanted it so: the Overview
// asks, once it answers.  After a No never again in this browser, nor where this browser has seen it on: then somebody switched it off
function updAsks() {
  if (updOn() && !store('updates-no')) store('updates-no', true);
  return settingValue('online_updates') === 'off' && !store('updates-no') && !searchAsks() && homeHow()[0] === 'ok';
}
async function updYes() { await set('online_updates', 'release'); if (updCheck.why) toast('Not switched on: this Echo cannot reach GitHub'); directHomePaint(); }
function updNo() { store('updates-no', true); directHomePaint(); toast('You can switch it on under System, Online updates'); }
const updNotes = () => (/^https:\/\//.test(dir.update.url) ? dirLink(dir.update.url, 'What is new') : null);

function updStatus() {
  if (!updOn()) return null;
  const u = dir.update, look = () => dirBtn('look', 'Look now', () => updAsk('look'), { class: 'small' });
  if (u.busy) return callout('info', h('p', { role: 'status' }, u.percent < 100 ? `Getting version ${u.latest}: ${u.percent} %` : 'Installing. The Echo starts again in a moment, and this page with it.'));
  if (u.newer) return callout(u.failed ? 'warn' : 'info', h('p', {}, h('b', {}, `Version ${u.latest} is ready. `), updNotes()), u.failed ? h('p', { class: 'why' }, big(u.failed)) : null, h('div', { class: 'btns', style: 'margin-top:8px' }, updBtn('install', 'Install…', { class: 'primary' })));
  if (u.failed) return callout('warn', h('p', {}, big(u.failed)), h('div', { class: 'btns', style: 'margin-top:8px' }, look()));
  return callout(u.looked ? 'ok' : 'info', h('p', {}, u.looked ? 'This is the newest version.' : 'It has not looked yet.'), h('div', { class: 'btns', style: 'margin-top:8px' }, look()));
}
