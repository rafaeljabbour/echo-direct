// Servers at home whose certificate no authority vouches for (src/hassmic/trust.h), mostly one they made themselves.  GET /api/direct has
// them ("certs"): at "host:port", now the fingerprint that was refused last, pin the one that is trusted.  Only the Echo decides which
// server can be trusted this way, never a public one; here is what somebody sees of it, the same for whatever is at that address.

const certAll = () => (dir && dir.certs) || [];
const certAt = (url) => { try { const u = new URL(url); return u.protocol === 'https:' ? `${u.hostname}:${u.port || 443}` : ''; } catch (e) { return ''; } };
const certOf = (url) => certAll().find((c) => c.now && c.at === certAt(url));
// As openssl and browsers write it, in lines that can be compared one by one
const certPrint = (hex) => h('pre', { class: 'cert-print' }, hex.toUpperCase().match(/.{16}/g).map((l) => l.match(/../g).join(':')).join('\n'));

// For the row of what is at URL: what is wrong with its certificate, and the button that goes on from there (named K); null when nothing is
function certSays(url) {
  const c = certOf(url);
  return c ? h('p', { class: 'help', role: 'status' }, c.good ? 'It has a new certificate, from a public authority.' : c.pin ? 'It shows another certificate than the one you trusted, so nothing was sent to it.'
    : c.known ? 'Its certificate does not fit this address, or has run out.' : 'It shows a certificate of its own, as servers at home mostly do.') : null;
}
function certBtn(k, url) {
  const c = certOf(url);
  return c ? dirBtn(k, 'Look at it…', () => certLook(c), { 'aria-label': `Look at it: the certificate of ${c.at}` }) : null;
}
// Somebody looks at C and decides: true when it is trusted, or needs no trust any more
async function certLook(c) {
  const out = c.until < new Date().toISOString().slice(0, 10), names = c.names || 'nobody in particular', print = (label, hex) => h('div', { class: 'field' }, h('b', {}, label), certPrint(hex));
  const how = h('details', { class: 'more' }, h('summary', {}, 'How to compare it'), h('p', { class: 'help' }, 'On the server itself, this shows the fingerprint of the certificate in a file:'), h('pre', { class: 'dir-copy' }, 'openssl x509 -noout -fingerprint -sha256 -in cert.pem'),
    h('p', { class: 'help' }, `Or open https://${c.at} in a browser on the server, and look for SHA-256 in the certificate’s details.`));
  const about = h('p', { class: 'help' }, `Made for ${names}. ${out ? 'It ran out on' : 'Valid until'} ${new Date(`${c.until}T12:00`).toLocaleDateString('en-US', { year: 'numeric', month: 'long', day: 'numeric' })}.`);
  const yes = await ask(c.good ? { title: 'Use the new certificate?', ok: 'Use it', body: [`${c.at} now has a certificate that a public authority vouches for. The Echo can check that by itself, so the one you trusted is no longer needed.`] }
    : c.pin ? { title: 'Trust another certificate?', ok: 'Trust the new one', danger: true, body: ['Did you renew the certificate, or set this server up anew? If not, press Cancel: something else may be answering in its place.', print('You trusted', c.pin), print(`${c.at} now shows`, c.now), about, how] }
      : { title: 'Trust this server?', ok: 'Trust it', body: [c.known ? `This certificate is from a public authority, but the Echo cannot use it for ${c.at}. If ${names} is a name of this server, better use that as the address: then there is nothing to trust, also after the certificate is renewed.`
        : 'This server shows a certificate of its own, as servers at home mostly do. No public authority vouches for it, so it could also be another device in your network that pretends to be your server. Nothing was sent to it yet.',
      print(`${c.at} shows`, c.now), about, 'Trust it if this is the fingerprint of your server. The Echo then takes this certificate from this server, and no other.', how] });
  if (!yes) return false;
  try { await dirPost(c.good ? `untrust ${c.at}` : `trust ${c.at} ${c.now}`); } catch (e) { toast(errText(e)); dirRefresh(); return false; }
  toast(c.good ? 'The Echo checks it by itself now' : 'Trusted'); certAgain(c.at);
  return true;
}
// Whatever is at the server AT is tried once more
function certAgain(at) {
  const here = (e) => !!e && certAt(e.goes_to) === at, what = dir.routes.flatMap((r, i) => (here(r) ? [String(i), ...(r.live && r.live.on ? [`live-${i}`] : [])] : []));
  for (const w of ['listen', 'speak']) { if (here(dir[w])) what.push(w); if (here(dir[w].backup)) what.push(`${w}-backup`); }
  dir.calendars.forEach((c, i) => { if (here(c)) what.push(`calendar-${i}`); });
  dirTry(...what); if (phone && phone.last && !phone.last.ok && here(phone)) phonePost('test');
  connAll().forEach((c, i) => { if (c.on && certAt(c.url) === at) connTest(i); });
}

// The trusted ones, in a folded part of the page that is there only while there are any
const certPins = () => certAll().filter((c) => c.pin);
const certFold = () => dirFold('certs', 'Trusted certificates', false, () => certPins().map((c) => c.at).join(', ') || null, (el) => el.append(...certPins().map((c) => h('div', { class: 'row info' },
  h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, c.at), certPrint(c.pin), certSays(`https://${c.at}`)),
  h('div', { class: 'ctl btns' }, certBtn(`cert ${c.at}`, `https://${c.at}`), dirBtn(`untrust ${c.at}`, 'Stop trusting…', () => certDrop(c), { 'aria-label': `Stop trusting ${c.at}` }))))));
async function certDrop(c) {
  if (!await ask({ title: `Stop trusting ${c.at}?`, ok: 'Stop trusting', danger: true, body: ['This Echo then sends nothing more to this server, until you trust it again or its certificate checks out. Your other Echos go on as they are.'] })) return;
  try { await dirPost(`untrust ${c.at}`); toast('No longer trusted'); certAgain(c.at); } catch (e) { toast(errText(e)); dirRefresh(); }
}
