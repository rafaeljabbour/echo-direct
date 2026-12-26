// Exercise the real login UI functions with a small stand-in for the DOM and peer /api/hello responses.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const app = fs.readFileSync(path.join(__dirname, '../../web/app.js'), 'utf8');
const fn = (name) => {
  const found = app.match(new RegExp(`^function ${name}\\(.*?^}`, 'ms'));
  assert.ok(found, name);
  return found[0];
};
const box = {
  children: [],
  set innerHTML(_) { this.children = []; },
  append(el) { this.children.push(el); },
  contains(el) { return this.children.includes(el); },
};
const pending = new Map(), clicks = [];
const ctx = vm.createContext({
  $: () => box, h: (_, attrs, textContent) => ({ attrs, textContent }),
  askThrough: (member, label) => clicks.push([member, label]),
  baseOf: (ip) => ip, within: () => undefined,
  fetch: (url) => new Promise((resolve) => pending.set(url, resolve)),
});
vm.runInContext(`${fn('helloLabel')}\n${fn('renderThrough')}`, ctx);

async function main() {
  const a = { node: 'echo-a', ip: 'a' }, b = { node: 'echo-b', ip: 'b' }, c = { node: 'echo-c', ip: 'c' };
  ctx.renderThrough([a, b, c]);
  const [, aa, bb, cc] = box.children;
  assert.equal(aa.textContent, 'Log in through echo-a');
  const reply = (ip, hello) => pending.get(`${ip}/api/hello`)({ ok: true, json: async () => hello });
  reply('a', { node: a.node, note: 'Cuisine <3', name: 'Echo Dot 3 112233' });
  reply('b', { node: b.node, note: '', name: 'Echo Dot 3 445566' });
  reply('c', { node: a.node, note: 'Wrong peer' });
  await new Promise(setImmediate);
  assert.equal(aa.textContent, 'Log in through Cuisine <3');
  assert.equal(bb.textContent, 'Log in through Echo Dot 3 445566');
  assert.equal(cc.textContent, 'Log in through echo-c');
  aa.attrs.onclick();
  assert.deepEqual(clicks, [[a, 'Cuisine <3']]);
  ctx.renderThrough([a]);
  const old = box.children[1];
  ctx.renderThrough([]);
  reply('a', { node: a.node, note: 'Late' });
  await new Promise(setImmediate);
  assert.equal(old.textContent, 'Log in through echo-a');
  // direct mode's pairing steps (direct_words.js): first on the Echo that is to take the network's key
  const words = fs.readFileSync(path.join(__dirname, '../../web/direct_words.js'), 'utf8').match(/^function directPairing\(.*?^}/ms)[0];
  const text = (x) => (Array.isArray(x) ? x.map(text).join('') : x == null ? '' : String(x));
  const page = vm.createContext({ others: new Map([['b', { echo: { hello: { node: 'echo-b' } } }], ['show', { echo: { hello: { node: 'echo-show', action: 'volume_keys' } } }],
    ['input', { echo: { hello: { node: 'echo-input', codename: 'cupcake' } } }]]), echo: { hello: { node: 'echo-a' } }, peerLabel: (n) => n, h: (tag, at, ...kids) => text(kids), callout: (kind, ...kids) => text(kids) });
  vm.runInContext(words, page);
  const steps = (...out) => page.directPairing(out);
  for (const [state, order] of [['none', /On echo-b, hold.*same on this Echo/], ['younger', /On echo-b, hold.*same on this Echo/], ['older', /On this Echo, hold.*same on echo-b/]])
    assert.match(steps({ node: 'echo-b', state })[0], order, state);
  assert.doesNotMatch(steps({ node: 'echo-b', state: 'none' })[0], /Echo Show|one Echo at a time/i);
  assert.match(steps({ node: 'echo-show', state: 'none' })[0], /On an Echo Show, keep both/);
  assert.match(steps({ node: 'echo-input', state: 'none' })[0], /no volume buttons/);
  assert.match(steps({ node: 'echo-b', state: 'none' }, { node: 'echo-show', state: 'none' })[1], /one Echo at a time/);
  console.log('web peer labels: the pairing steps, in the order the network needs');
  console.log('web peer labels: note, fallbacks, stable target and stale reply ok');
}
main().catch((err) => { console.error(err); process.exitCode = 1; });
