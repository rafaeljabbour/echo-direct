// The AI page's card "Radio" (direct_radio.c): what plays, the favourites, and a search in the directory of stations the
// Echo asks (Radio Browser).  GET /api/direct-radio has all of it; stations are named by their id, never by an address.

let dirRadioNow = null, dirRadioTimer = null, dirRadioAsked = 0, dirRadioSig = '';

const DIR_RADIO_STATE = { tuning: 'connecting…', playing: 'playing', reconnecting: 'dropped, connecting again…', paused: 'stopped' };
const dirRadioStar = (id) => dirRadioNow.favourites.some((f) => f.id === id);
const dirRadioIs = (id) => dirRadioNow.station && dirRadioNow.station.id === id && ['tuning', 'playing', 'reconnecting'].includes(dirRadioNow.state);
const dirRadioLand = (cc) => { try { return cc ? new Intl.DisplayNames(['en'], { type: 'region' }).of(cc) : ''; } catch (e) { return cc; } };

// kept from one drawing to the next, so that what is being typed stays
const dirRadioBox = h('input', { type: 'search', id: 'radio-words', placeholder: 'CBC Radio One, jazz, Toronto…', maxlength: 70, autocomplete: 'off', enterkeyhint: 'search' });

const dirRadioCard = directCard({
  id: 'radio', title: 'Radio', order: 50, open: false,
  summary: () => {
    if (!dirRadioNow) return '';
    const n = dirRadioNow.favourites.length;
    return dirRadioNow.station && dirRadioIs(dirRadioNow.station.id) ? `${dirRadioNow.station.name}, ${DIR_RADIO_STATE[dirRadioNow.state]}` : n ? `${n} favourite${n > 1 ? 's' : ''}` : 'Internet radio, no account needed';
  },
  render: (el) => {
    if (!dirRadioNow) { el.append(h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…'))); return; }
    if (!dirRadioNow.running) { el.append(h('div', { class: 'row info' }, h('p', { class: 'help' }, 'The radio works when the Echo answers directly. Home Assistant plays stations of its own.'))); return; }
    const s = dirRadioNow.search, now = dirRadioNow.station, typing = document.activeElement === dirRadioBox;
    el.append(...[
      h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Say “play some jazz radio”, “play CBC Radio One”, “next station” or “stop the radio”. “Save this station” makes it a favourite.')),
      now && dirRadioRow(now, dirRadioNow.state === 'failed' ? `Does not play: ${dirRadioNow.why}` : DIR_RADIO_STATE[dirRadioNow.state] || ''),
      ...dirRadioNow.favourites.filter((f) => !now || f.id !== now.id).map((f) => dirRadioRow(f, '')),
      h('form', { class: 'row info', onsubmit: (e) => { e.preventDefault(); const w = dirRadioBox.value.trim(); if (w) dirRadioPost(`search ${w}`); else dirRadioBox.focus(); } },
        h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('label', { for: 'radio-words' }, 'Find a station')), h('div', { class: 'row-val' }, dirRadioBox), h('p', { class: 'help' }, 'A name, a kind of music or a town. The words go to the free directory radio-browser.info; a station sees your internet address while it plays.')),
        h('div', { class: 'ctl btns' }, h('button', { type: 'submit', disabled: s.busy }, s.busy ? 'Searching…' : 'Search'))),
      s.why && h('div', { class: 'row info' }, h('p', { class: 'help', role: 'status' }, s.why)),
      ...s.stations.filter((f) => (!now || f.id !== now.id) && !dirRadioStar(f.id)).map((f) => dirRadioRow(f, '')),
    ].filter(Boolean));
    if (typing) queueMicrotask(() => dirRadioBox.focus());
  },
});

function dirRadioRow(s, state) {
  const on = dirRadioIs(s.id), star = dirRadioStar(s.id);
  const what = [state && state[0].toUpperCase() + state.slice(1), dirRadioLand(s.country), s.own && s.name].filter(Boolean).join(' · ');
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, s.own || s.name), what ? h('div', { class: 'row-val' }, what) : null),
    h('div', { class: 'ctl btns' },
      h('button', { onclick: () => dirRadioPost(on ? 'stop' : `play ${s.id}`), 'aria-label': `${on ? 'Stop' : 'Play'} ${s.own || s.name}` }, on ? 'Stop' : 'Play'),
      star ? h('button', { onclick: () => dirRadioName(s), 'aria-label': `Name for ${s.name}` }, 'Name…') : null,
      h('button', { onclick: () => dirRadioPost(`${star ? 'unstar' : 'star'} ${s.id}`), title: star ? 'Remove from the favourites' : 'Add to the favourites', 'aria-pressed': String(star), 'aria-label': `Favourite: ${s.name}` }, star ? '★' : '☆')));
}
function dirRadioName(s) {
  const name = dirInput('radio-name', s.own, { placeholder: s.name, maxlength: 50 });
  const f = dirForm('A name for this station', async () => { const v = name.value.trim(); await dirRadioSend(`name ${s.id} ${v}`); toast('Saved'); return null; });
  f.show(h('div', { class: 'field' }, h('label', { for: 'radio-name' }, 'Name'), name, h('p', { class: 'help' }, `What you say to hear ${s.name}: “play” and this name. Empty: its own.`)));
  name.focus();
}

async function dirRadioSend(body) { const r = (await echo.call('POST', '/api/direct-radio', enc.encode(body))).json(); dirRadioAsked++; dirRadioTake(r); }
async function dirRadioPost(body) { try { await dirRadioSend(body); } catch (e) { toast(errText(e)); } }
function dirRadioTake(r) {
  const sig = JSON.stringify(r); dirRadioNow = r;
  if (sig !== dirRadioSig) { dirRadioSig = sig; dirRadioCard.redraw(); }
  dirRadioNext();
}
async function dirRadioRead() {
  const n = ++dirRadioAsked;
  try { const r = (await echo.call('GET', '/api/direct-radio')).json(); if (n === dirRadioAsked) dirRadioTake(r); } catch (e) { if (n === dirRadioAsked) dirRadioNext(); }
}
function dirRadioNext() {
  clearTimeout(dirRadioTimer);
  if (curPage !== 'ai') return;
  const soon = dirRadioNow && (dirRadioNow.search.busy || ['tuning', 'reconnecting'].includes(dirRadioNow.state));
  dirRadioTimer = setTimeout(() => document.hidden ? dirRadioNext() : dirRadioRead(), soon ? 800 : dirOpen.get('radio') ? 4000 : 15000);
}
directReady(dirRadioRead);
