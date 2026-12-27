// The AI page's card "Radio & podcasts" (direct_radio.c): what plays, the favorites, and a search in the directory of stations the
// Echo asks (Radio Browser).  GET /api/direct-radio has all of it; stations are named by their id, never by an address.

let dirRadioNow = null, dirRadioTimer = null, dirRadioAsked = 0, dirRadioSig = '';

const DIR_RADIO_STATE = { tuning: 'connecting…', playing: 'playing', reconnecting: 'dropped, connecting again…', paused: 'stopped' };
const dirRadioStar = (id) => dirRadioNow.favourites.some((f) => f.id === id);
const dirRadioIs = (id) => dirRadioNow.station && dirRadioNow.station.id === id && ['tuning', 'playing', 'reconnecting'].includes(dirRadioNow.state);
const dirRadioLand = (cc) => { try { return cc ? new Intl.DisplayNames(['en'], { type: 'region' }).of(cc) : ''; } catch (e) { return cc; } };

// kept from one drawing to the next, so that what is being typed stays
const dirRadioBox = h('input', { type: 'search', id: 'radio-words', placeholder: 'CBC Radio One, jazz, Toronto…', maxlength: 70, autocomplete: 'off', enterkeyhint: 'search' });

const dirRadioCard = directCard({
  id: 'radio', title: 'Radio & podcasts', group: 'does', order: 20, open: false,
  summary: () => {
    if (!dirRadioNow) return '';
    const n = dirRadioNow.favourites.length, pod = dirRadioNow.podcast;
    if (pod) return `${pod.show}, ${dirPodcastState()}`;
    if (dirSoundOn()) return `${dirSound(dirRadioNow.sounds.find((s) => s.id === dirRadioNow.sound))}, playing`;
    return dirRadioNow.station && dirRadioIs(dirRadioNow.station.id) ? `${dirRadioNow.station.name}, ${DIR_RADIO_STATE[dirRadioNow.state]}` : n ? `${n} favorite${n > 1 ? 's' : ''}` : 'No account needed';
  },
  render: (el) => {
    if (!dirRadioNow) { el.append(h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Reading…'))); return; }
    if (!dirRadioNow.running) { el.append(h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Radio and podcasts work when the Echo answers directly. Home Assistant plays stations of its own.'))); return; }
    const s = dirRadioNow.search, now = dirRadioNow.station, typing = document.activeElement === dirRadioBox;
    el.append(...[
      h('div', { class: 'row info' }, h('p', { class: 'help' }, 'Say “play some jazz radio”, “play CBC Radio One”, “next station” or “stop the radio”. “Save this station” makes it a favorite. For podcasts: “play the latest Daily”, “back thirty seconds”, “go on where I was”.')),
      dirRadioNow.stops_in ? h('div', { class: 'row info' }, h('p', { class: 'help' }, `Sleep timer: the music fades out in ${Math.ceil(dirRadioNow.stops_in / 60)} min.`)) : null,
      dirRadioNow.podcast && dirPodcastRow(dirRadioNow.podcast),
      now && dirRadioRow(now, dirRadioNow.state === 'failed' ? `Does not play: ${dirRadioNow.why}` : DIR_RADIO_STATE[dirRadioNow.state] || ''),
      ...dirRadioNow.favourites.filter((f) => !now || f.id !== now.id).map((f) => dirRadioRow(f, '')),
      dirSoundRow(),
      h('form', { class: 'row info', 'data-live': 'radio search', 'data-says': s.busy ? 'Searching' : s.why || `${plural(s.stations.length, 'station')} found`, onsubmit: (e) => { e.preventDefault(); if (s.busy) return; const w = dirRadioBox.value.trim(); if (w) dirRadioPost(`search ${w}`); else dirRadioBox.focus(); } },
        h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, h('label', { for: 'radio-words' }, 'Find a station')), h('div', { class: 'row-val' }, dirRadioBox), h('p', { class: 'help' }, 'A name, a kind of music or a town. The words go to the free directory radio-browser.info; a station sees your internet address while it plays.')),
        h('div', { class: 'ctl btns' }, h('button', { type: 'submit', 'aria-disabled': s.busy ? 'true' : null }, s.busy ? 'Searching…' : 'Search'))),
      s.why && h('div', { class: 'row info' }, h('p', { class: 'help' }, s.why)),
      ...s.stations.filter((f) => (!now || f.id !== now.id) && !dirRadioStar(f.id)).map((f) => dirRadioRow(f, '')),
    ].filter(Boolean));
    if (typing) queueMicrotask(() => dirRadioBox.focus());
  },
});

// sounds to sleep by, made on the Echo: one row, a button each; the one that plays is pressed, and pressed again it stops
const dirSound = (s) => s.name[0].toUpperCase() + s.name.slice(1);
const dirSoundOn = () => dirRadioNow.sound && ['tuning', 'playing'].includes(dirRadioNow.state);
function dirSoundRow() {
  const on = dirSoundOn() ? dirRadioNow.sound : '';
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, 'Sleep sounds'),
      h('div', { class: 'row-val btns' }, dirRadioNow.sounds.map((s) => h('button', { class: s.id === on ? 'primary' : null, 'data-k': `sound ${s.id}`, 'aria-pressed': String(s.id === on), onclick: () => dirRadioPost(s.id === on ? 'stop' : `sound ${s.id}`) }, dirSound(s)))),
      h('p', { class: 'help' }, 'Say “play rain for an hour”: it fades out by itself. The Echo makes these sounds, without the internet.')));
}
const dirMinutes = (s) => `${Math.floor(s / 60)}`;
const dirPodcastState = () => dirRadioNow.state === 'paused' ? 'paused' : dirRadioNow.state === 'failed' ? `does not play: ${dirRadioNow.why}` : DIR_RADIO_STATE[dirRadioNow.state];
function dirPodcastRow(p) {
  const on = ['tuning', 'playing', 'reconnecting'].includes(dirRadioNow.state);
  const time = p.length ? `${dirMinutes(p.at)} of ${dirMinutes(p.length + 30)} min` : `${dirMinutes(p.at)} min`;
  const move = (secs, text, label) => h('button', { onclick: () => dirRadioPost(`seek ${secs}`), 'data-k': `podcast ${secs}`, 'aria-label': label }, text);
  return h('div', { class: 'row info' },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, p.episode), h('div', { class: 'row-val' }, [p.show, dirPodcastState(), time].filter(Boolean).join(' · ')),
      p.length ? h('div', { class: 'progress thin' }, h('div', { style: `width:${Math.min(100, p.at / p.length * 100)}%` })) : null),
    h('div', { class: 'ctl btns' }, move(-30, '−30 s', 'Back 30 seconds'), h('button', { 'data-k': 'podcast go', onclick: () => dirRadioPost(on ? 'stop' : 'go') }, on ? 'Pause' : 'Go on'), move(30, '+30 s', 'On 30 seconds')));
}
function dirRadioRow(s, state) {
  const on = dirRadioIs(s.id), star = dirRadioStar(s.id);
  const what = [state && state[0].toUpperCase() + state.slice(1), dirRadioLand(s.country), s.own && s.name].filter(Boolean).join(' · ');
  return h('div', { class: 'row info', ...(state ? { 'data-live': 'radio now', 'data-says': `${s.own || s.name}: ${state}` } : {}) },
    h('div', { class: 'row-t' }, h('div', { class: 'row-label' }, s.own || s.name), what ? h('div', { class: 'row-val' }, what) : null),
    h('div', { class: 'ctl btns' },
      h('button', { onclick: () => dirRadioPost(on ? 'stop' : `play ${s.id}`), 'aria-label': `${on ? 'Stop' : 'Play'} ${s.own || s.name}` }, on ? 'Stop' : 'Play'),
      star ? h('button', { onclick: () => dirRadioName(s), 'aria-label': `Name for ${s.name}` }, 'Name…') : null,
      h('button', { onclick: () => dirRadioPost(`${star ? 'unstar' : 'star'} ${s.id}`), title: star ? 'Remove from the favorites' : 'Add to the favorites', 'aria-pressed': String(star), 'aria-label': `Favorite: ${s.name}` }, star ? '★' : '☆')));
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
  const p = r.podcast, sig = JSON.stringify([r, p && Math.floor(p.at / 15), Math.ceil(r.stops_in / 60)], (k, v) => k === 'at' || k === 'stops_in' ? 0 : v); dirRadioNow = r;     // (a podcast's place moves on: drawn again four times a minute)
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
