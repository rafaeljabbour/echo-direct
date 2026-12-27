// The settings page for whoever hears it and works it by keyboard (web/app.js say, place, keepFocus, openDialog, slider, radios), on a small stand-in for
// the DOM: the keyboard keeps its place over a redraw and a dialog, what changed is said once and at rest nothing is, also while a dialog is open.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const app = fs.readFileSync(path.join(__dirname, '../../web/app.js'), 'utf8');
const PARTS = ['h', 'keepFocus', 'HEAD', 'saying', 'say', 'sayNow', 'tellsMove', 'toast', 'there', 'focusOn', 'SPOTS', 'place', 'openDialog', 'swap', 'slider', 'radios', 'radioOn'];
const take = (name) => { const [m] = app.match(new RegExp(`^(?:function ${name}\\(.*?^}|const ${name} = .*?;$)`, 'ms')) || ['']; return m; };       // (an older app.js has not got all of them: what it does then says so)

const camel = (k) => k.slice(5).replace(/-(.)/g, (_, c) => c.toUpperCase());
// one part of a selector: tag, .class, [attr], [attr=value], :not(part)
function fits(e, sel) {
  const [up, own] = sel.includes(' > ') ? sel.split(' > ') : [null, sel];
  if (up && !(e.parentNode && fits(e.parentNode, up))) return false;
  return own.match(/:not\((?:\[[^\]]*\]|[^)]*)\)|\[[^\]]*\]|\.[\w-]+|[\w-]+/g).every((p) => {
    if (p.startsWith(':not(')) return !fits(e, p.slice(5, -1));
    if (p[0] === '.') return e.className.split(' ').includes(p.slice(1));
    if (p[0] !== '[') return e.tagName === p.toUpperCase();
    const [k, v] = p.slice(1, -1).split('='); return e.attrs.has(k) && (v === undefined || e.attrs.get(k) === v);
  });
}
class Text { constructor(t) { this.textContent = t; } isEqualNode(o) { return o.textContent === this.textContent && !o.tagName; } }
class El {
  constructor(tag) { Object.assign(this, { tagName: tag.toUpperCase(), attrs: new Map(), childNodes: [], parentNode: null, on: {}, value: '', classList: { add() {}, remove() {} }, style: { setProperty() {} } }); }
  get dataset() { return Object.fromEntries([...this.attrs].filter(([k]) => k.startsWith('data-')).map(([k, v]) => [camel(k), v])); }
  get className() { return this.attrs.get('class') || ''; } set className(v) { this.attrs.set('class', v); }
  get id() { return this.attrs.get('id') || ''; } get min() { return this.attrs.get('min'); } get max() { return this.attrs.get('max'); }
  get tabIndex() { return this.attrs.has('tabindex') ? +this.attrs.get('tabindex') : ['BUTTON', 'INPUT', 'SELECT', 'A'].includes(this.tagName) ? 0 : -1; }
  get textContent() { return this.childNodes.map((c) => c.textContent).join(''); } set textContent(t) { this.replaceChildren(new Text(t)); }
  get parentElement() { return this.parentNode; } get isConnected() { return this === page.body || !!(this.parentNode && this.parentNode.isConnected); }
  setAttribute(k, v) { this.attrs.set(k, String(v)); } getAttribute(k) { return this.attrs.has(k) ? this.attrs.get(k) : null; } hasAttribute(k) { return this.attrs.has(k); } removeAttribute(k) { this.attrs.delete(k); }
  append(...kids) { for (const k of kids) { if (k.parentNode) k.remove(); k.parentNode = this; this.childNodes.push(k); } }
  remove() { const p = this.parentNode; if (p) { p.childNodes = p.childNodes.filter((x) => x !== this); this.parentNode = null; lost(); } }
  replaceChildren(...kids) { for (const c of this.childNodes) c.parentNode = null; this.childNodes = []; this.append(...kids); lost(); }
  replaceWith(e) { const p = this.parentNode; p.childNodes[p.childNodes.indexOf(this)] = e; e.parentNode = p; this.parentNode = null; lost(); }
  contains(e) { for (; e; e = e.parentNode) if (e === this) return true; return false; }
  matches(s) { return s.split(/, */).some((x) => fits(this, x)); } closest(s) { for (let e = this; e; e = e.parentNode) if (e.matches(s)) return e; return null; }
  all() { return this.childNodes.flatMap((c) => (c instanceof El ? [c, ...c.all()] : [])); }
  querySelectorAll(s) { return this.all().filter((e) => e.matches(s)); } querySelector(s) { return this.querySelectorAll(s)[0] || null; }
  isEqualNode(o) { return o.tagName === this.tagName && JSON.stringify([...o.attrs]) === JSON.stringify([...this.attrs]) && o.childNodes.length === this.childNodes.length && this.childNodes.every((c, i) => c.isEqualNode(o.childNodes[i])); }
  addEventListener(n, f) { (this.on[n] = this.on[n] || []).push(f); } focus() { if (!this.disabled && this.isConnected) page.activeElement = this; } click() { this.onclick(); }
  showModal() { this.attrs.set('open', ''); this.was = page.activeElement; }
  close() { this.attrs.delete('open'); page.activeElement = this.was && this.was.isConnected ? this.was : page.body; for (const f of [...(page.on.close || []), this.onclose, ...(this.on.close || [])]) if (f) f({ target: this }); }
}
const page = { on: {}, body: null, activeElement: null, addEventListener(n, f) { (this.on[n] = this.on[n] || []).push(f); }, querySelectorAll: (s) => page.body.querySelectorAll(s), createElement: (t) => new El(t), createTextNode: (t) => new Text(t) };
page.body = page.activeElement = new El('body');
const lost = () => { if (!page.activeElement.isConnected) page.activeElement = page.body; };

let later = [];
const ctx = vm.createContext({ document: page, Node: class { static [Symbol.hasInstance](x) { return x instanceof El || x instanceof Text; } }, $: (id) => page.body.querySelectorAll('[id]').find((e) => e.id === id), clearTimeout: () => {}, setTimeout: (f, ms) => { later.push([ms, f]); return later.length; } });
vm.runInContext(`${PARTS.map(take).join('\n')}\n${PARTS.filter(take).map((n) => `this.${n} = ${n};`).join('')}`, ctx);
page.addEventListener('close', () => ctx.tellsMove());
const { h } = ctx, box = h('div', {}), now = () => page.activeElement;
page.body.append(h('div', { id: 'tells' }, h('div', { id: 'said' }), h('div', { id: 'toast' })), box);

// the keyboard, first: a timer cancelled by keyboard.  The next row has its place, not the button in it, which would cancel that one too
const rows = (names, more = {}) => h('div', { class: 'card' }, h('div', { role: 'heading' }, 'Timers'), names.map((n) => h('div', { class: 'row', ...more[n] }, h('span', {}, n), h('button', { 'data-k': `cancel ${n}` }, 'Cancel'))));
const draw = (...a) => ctx.keepFocus(box, () => box.replaceChildren(rows(...a))), on = (k) => box.querySelectorAll('button').find((b) => b.dataset.k === k).focus();
draw(['tea', 'eggs', 'pasta']); on('cancel eggs'); draw(['tea', 'eggs', 'pasta']); assert.equal(now().dataset.k, 'cancel eggs');
draw(['tea', 'pasta']); assert.equal(now().className, 'row', 'the keyboard is at the top of the page again'); assert.match(now().textContent, /^pasta/);
on('cancel pasta'); draw(['tea']); assert.match(now().textContent, /^tea/); on('cancel tea'); draw([]); assert.equal(now().textContent, 'Timers');
page.activeElement = page.body; draw(['tea']); assert.equal(now(), page.body, 'a redraw takes the keyboard from nowhere');

const run = () => { for (let n = 0; n < 5; n++) { const now_ = later.filter(([ms]) => ms <= 150); later = later.filter(([ms]) => ms > 150); for (const [, f] of now_) f(); } };
const said = () => { run(); const s = ctx.$('said'), t = s.childNodes.map((p) => p.textContent); s.replaceChildren(); return t; };

// what changed is said, once: not the first ones, not what is as it was
const live = (says) => ({ tea: { 'data-live': 'tea', 'data-says': says } });
draw(['tea'], live('Tea: not tried')); said(); draw(['tea'], live('Tea: works')); assert.deepEqual(said(), ['Tea: works']);
draw(['tea'], live('Tea: works')); assert.deepEqual(said(), [], 'said again at every look');
draw(['tea', 'eggs'], { ...live('Tea: works'), eggs: { 'data-live': 'eggs', 'data-says': 'Eggs: work' } }); assert.deepEqual(said(), ['Eggs: work']);
box.className = 'hidden'; draw(['tea'], live('Tea: gone')); assert.deepEqual(said(), [], 'a page that does not show speaks'); box.className = '';

// a dialog shuts out what is beside it: what is said stands in it, and comes back with what was said last as it closes.  The keyboard goes back too, to a button drawn anew
draw(['tea', 'eggs']); on('cancel eggs'); const dlg = h('dialog', {}, h('button', {}, 'OK')); dlg.onclose = () => dlg.remove(); ctx.openDialog(dlg); dlg.querySelector('button').focus();
ctx.toast('Copied'); assert.ok(dlg.contains(ctx.$('said'))); assert.deepEqual(said(), ['Copied']);
draw(['tea', 'eggs']); assert.equal(now().textContent, 'OK', 'a redraw behind a dialog takes its keyboard');
ctx.toast('Saved'); dlg.close(); assert.deepEqual(said(), ['Saved']); assert.equal(ctx.$('tells').parentNode, page.body); assert.equal(now().dataset.k, 'cancel eggs'); assert.ok(now().isConnected);

// what is the same stays the same node, for whoever is reading there
const tile = (t) => h('a', {}, t), tiles = h('div', {}); ctx.swap(tiles, tile('a'), tile('b')); const [a] = tiles.childNodes; ctx.swap(tiles, tile('a'), tile('c')); assert.equal(tiles.childNodes[0], a); assert.equal(tiles.textContent, 'ac');

// a slider says its value in words, not its bare number, and says it once
const s = ctx.slider({ min: '0', max: '100' }, (v) => `${v} %`); s.r.value = '40'; s.r.oninput(); assert.equal(s.r.getAttribute('aria-valuetext'), '40 %'); assert.equal(s.el.querySelector('output').getAttribute('aria-live'), 'off');
// a choice: one stop for Tab, the arrows go round without taking anything, space takes
let got = ''; const cards = ['x', 'y', 'z'].map((n) => h('div', { role: 'radio', onclick: () => { got += n; } }, n)), group = ctx.radios('Word', cards), key = (k) => group.onkeydown({ key: k, target: now(), preventDefault() {} });
box.replaceChildren(group); ctx.radioOn(cards, 1); assert.deepEqual(cards.map((c) => c.tabIndex), [-1, 0, -1]); assert.equal(cards[1].getAttribute('aria-checked'), 'true');
cards[1].focus(); key('ArrowDown'); key('ArrowDown'); assert.equal(now(), cards[0]); assert.equal(got, ''); key(' '); assert.equal(got, 'x');
ctx.radioOn(cards, -1); assert.equal(cards[0].tabIndex, 0, 'nothing taken: no way in by Tab');

// each name of its own: what is a heading is one, and no button is only called "What this does"
assert.doesNotMatch(app, /h\('div', \{ class: 'sub-head/); assert.doesNotMatch(app, /'aria-label': 'What this does'/);
console.log('web reader: the keyboard keeps its place, what changed is said once');
