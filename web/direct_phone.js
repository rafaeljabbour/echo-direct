// The AI page's card "Your phone" (direct_phone.c): texts to it through the app ntfy, and a ring to find it by.  GET /api/phone says of
// its address only the server.  What the server took is known here; what the phone made of it is not, so the page asks the reader to look.

let phone = null, phoneTimer = null, phoneAsked = 0;        // (an answer that a later question overtook is not taken)

const phoneCard = directCard({
  id: 'phone', title: 'Your phone', group: 'does', order: 30, open: false, of: () => dir.certs,
  summary: () => (!phone ? '' : !phone.set ? 'Not set up' : phoneFailed() ? 'The last text was not sent' : 'On'),
  render: (el) => {
    if (!phone) { el.append(h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…'))); return; }
    const row = (label, val, help, ...ctl) => h('div', { class: 'row info' }, h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, label), h('div', { class: 'row-val' }, val), help), h('div', { class: 'ctl btns' }, ctl));
    const p = (...x) => h('p', { class: 'help' }, ...x), w = homeWake();
    if (!phone.set) {
      el.append(row('Texts from the Echo', 'Off', p(`“${w}, send me the shopping list.” “Send that address to my phone.” “Where is my phone?” It takes a minute and a free app, for iPhone and Android.`), dirBtn('phone set', 'Set up…', phoneForm, { class: 'primary' })));
      return;
    }
    const busy = !!(phone.last && phone.last.busy), send = (key, text, what) => dirBtn(key, text, () => busy || phonePost(what), { 'aria-disabled': busy ? 'true' : null });
    el.append(row('Texts from the Echo', ['On', h('span', { class: 'row-val-sub' }, `through ${phone.goes_to.replace(/^https:\/\//, '')}`)], [p(`“${w}, send me the shopping list.” An alarm that the Echo hears comes here too.`), phoneLast()],
      phoneFailed() && certBtn('phone test', phone.goes_to) || send('phone test', 'Send a test', 'test'), dirBtn('phone set', 'Change…', phoneForm, { 'aria-label': 'Change your phone' })),
    row('Where is my phone?', 'The Echo makes it ring', [p(`Say “${w}, where is my phone?” A muted phone stays silent, unless you switch this on in the ntfy app’s settings:`),
      h('ul', { class: 'help phone-steps' }, h('li', {}, h('b', {}, 'iPhone'), ': “Critical alerts for max priority”'), h('li', {}, h('b', {}, 'Android'), ': “Keep alerting for highest priority”. It then rings until you find it.'))],
    send('phone ring', 'Let it ring', 'ring')),
    dirOnOff('phone-rings', 'Tell me when nobody stops an alarm or a timer', phone.rings, 'A text once it has rung for all its time: an alarm an hour, a timer a minute. Only a hint: without the internet or power, none comes.',
      (want) => phonePost(`rings ${want ? 'on' : 'off'}`)));
  },
});

const phoneFailed = () => !!phone.last && !phone.last.busy && !phone.last.ok;
function phoneLast() {
  const l = phone.last;
  if (!l) return null;
  return (phoneFailed() && certSays(phone.goes_to)) || h('p', { class: 'help dir-test ' + (l.busy ? '' : l.ok ? 'ok' : 'bad'), 'data-live': 'phone', 'data-says': l.busy ? 'Sending' : l.ok ? 'Sent to your phone' : `Not sent: ${l.why}` }, l.busy ? 'Sending…'
    : l.ok ? [h('b', {}, `Sent ${dirAgo(l.ago_s)}.`), ' Nothing on your phone? Check that the name in the app is the same, and that the app may show notifications.'] : [h('b', {}, `Not sent ${dirAgo(l.ago_s)}`), `: ${l.why}.`]);
}

// A name nobody guesses and anybody can type: twelve of 31 letters and digits that do not look alike
function phoneName() {
  const from = 'abcdefghjkmnpqrstuvwxyz23456789', out = [];
  while (out.length < 12) for (const x of crypto.getRandomValues(new Uint8Array(24))) if (x < 248 && out.length < 12) out.push(from[x % 31]);
  return `echo-${out.join('').replace(/(.{4})(?=.)/g, '$1-')}`;
}
// ADDRESS with TOKEN as ntfy takes both in one (docs.ntfy.sh/publish, "Query param"), so that there is one secret to keep
const phoneAddress = (address, token) => (token ? `${address}?auth=${btoa(`Bearer ${token}`).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '')}` : address);

function phoneForm() {
  const name = phoneName(), box = h('pre', { class: 'dir-copy', tabindex: '0', role: 'textbox', 'aria-readonly': 'true', 'aria-label': 'The name' }, name), pick = () => { box.focus(); getSelection().selectAllChildren(box); };
  const url = dirInput('phone-url', '', { placeholder: `https://ntfy.example.com/${name}` }), token = dirInput('phone-token', '', { type: 'password' });
  const f = dirForm('Your phone', async () => {
    const u = url.value.trim(), k = token.value.trim();
    if (!u && k) return dirBad(url, 'The token needs the address of your server too.');
    if (u && !/^https?:\/\/[^\s@#/]+\/[^\s@#]+$/.test(u)) return dirBad(url, 'That is not a whole address: it starts with https:// and ends with your topic.');
    if (k && (dirKeyBad(k) || u.includes('?'))) return dirBad(token, dirKeyBad(k) ? 'That is not a token: it has spaces or other characters no token has.' : 'With a token the address must have no “?”.');
    await phoneSave(phoneAddress(u || `https://ntfy.sh/${name}`, k));
    await phonePost('test'); toast('Saved. A test is on its way to your phone'); return null;
  }, undefined, phone.set ? { label: 'Remove…', do: phoneOff } : null);
  const own = h('details', { class: 'more dir-form-more' }, h('summary', {}, 'I have an ntfy server of my own'),
    dirField('phone-url', 'Address', url, 'With the topic at its end. In the app, choose “Use another server” when you subscribe.'), dirField('phone-token', 'Access token', token, 'If the topic is protected.'));
  f.show(h('ol', { class: 'phone-steps' },
    h('li', {}, 'On your phone, install the free app ntfy: ', dirLink('https://apps.apple.com/us/app/ntfy/id1625396347', 'iPhone'), ' or ', dirLink('https://play.google.com/store/apps/details?id=io.heckel.ntfy', 'Android'), '. Open it, and allow it to show notifications.'),
    h('li', {}, 'In the app, press + and type this name, then Subscribe:', h('div', { class: 'dir-copy-row' }, box, h('button', { type: 'button', class: 'small', 'aria-label': 'Copy the name', onclick: () => { pick(); toast(document.execCommand('copy') ? 'Copied' : 'Press Ctrl+C to copy it'); } }, 'Copy'))),
    h('li', {}, 'Press Save here. A test comes to your phone.')),
  h('p', { class: 'help' }, 'The name is made up for you. Whoever knows it can read the texts, so keep it like a password; it is not shown again. A second phone? Type it there too, now. The texts go through ntfy.sh, which keeps them for twelve hours.'), own);
  box.focus();
}

async function phonePost(body) {
  phoneAsked++;
  try { phone = (await echo.call('POST', '/api/phone', body)).json(); phoneCard.redraw(); phoneNext(); } catch (e) { toast(errText(e)); }
}
async function phoneSave(address) {
  phoneAsked++;
  phone = (await echo.call('POST', '/api/phone', (ctr) => `save ${hex(seal2(echo.k, ctr, enc.encode(JSON.stringify({ phone: address })), 'hassmic seal 2'))}`)).json();
  dirOpen.set('phone', true); if (phoneCard.el) phoneCard.el.open = true;
  phoneCard.redraw();
}
async function phoneOff() {
  if (!await ask({ title: 'Remove your phone?', ok: 'Remove', danger: true, body: ['Its address goes from the Echo, and nothing is sent to it any more. The app on the phone stays as it is.'] })) return;
  try { await phoneSave(''); toast('Removed'); } catch (e) { toast(errText(e)); }
}
// Read when the page opens, then now and then while the card is unfolded, and soon after something was sent
async function phoneRead() {
  const n = ++phoneAsked, sending = phone && phone.last && phone.last.busy;
  try { const p = (await echo.call('GET', '/api/phone')).json(); if (n === phoneAsked) { phone = p; phoneCard.redraw(); if (sending && !p.last.busy && !p.last.ok) dirRefresh(); } } catch (e) { /* the next look */ }
  phoneNext();
}
function phoneNext() {
  clearTimeout(phoneTimer);
  if (curPage === 'ai') phoneTimer = setTimeout(() => (document.hidden ? phoneNext() : phoneRead()), phone && phone.last && phone.last.busy ? 700 : 15000);
}
directReady(phoneRead);
