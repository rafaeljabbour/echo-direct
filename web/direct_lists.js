// The Overview's card with the home's lists, in direct mode (GET /api/direct lists, POST "list {do, list, items}", to take something off "list {do, marks}"; direct_lists.c)

const listSay = (w) => `Say “${w}, put milk and eggs on the shopping list” or “what is on the shopping list?”.${dir.echos.length ? ' All your paired Echos have the same lists.' : ''}`;
async function listDo(what, done) { try { await dirPost(`list ${JSON.stringify(what)}`); toast(done); } catch (e) { toast(errText(e)); } }

function homeLists() {
  const clear = async (l) => { if (await ask({ title: `Clear ${l.list}?`, ok: 'Clear it', danger: true, body: [`${big(plural(l.items.length, 'thing'))} will be taken off${dir.echos.length ? ', at all your paired Echos' : ''}.`] })) listDo({ do: 'clear', list: l.list }, `${big(l.list)} is empty`); };
  return titled('Lists', ...dir.lists.map((l) => h('div', { class: 'list' },
    h('div', { class: 'list-head' }, h('h4', {}, big(l.list)), h('span', {}, String(l.items.length)), h('button', { class: 'link', 'data-k': `list clear ${l.list}`, 'aria-label': `Clear ${l.list}`, onclick: () => clear(l) }, 'Clear…')),
    h('ul', {}, l.items.map((x, i) => h('li', {}, h('button', { class: 'list-item', 'data-k': `list ${l.list} ${x}`, 'aria-label': `Done: ${x}`, onclick: () => listDo({ do: 'remove', marks: [l.marks[i]] }, `Done: ${x}`) }, h('span', { class: 'list-tick' }, icon('check')), h('span', {}, x))))))),
  dir.lists.length ? null : h('div', { class: 'row info' }, h('p', { class: 'help' }, `None yet. ${listSay(homeWake())}`)),
  h('div', { class: 'card-foot' }, h('button', { class: 'small', 'data-k': 'list add', onclick: listAdd }, 'Add…')));
}
function listAdd() {
  const what = h('textarea', { id: 'list-what', rows: 4 }), name = h('input', { id: 'list-name', type: 'text', maxlength: '60', list: 'list-names', value: dir.lists.length ? big(dir.lists[0].list) : 'Shopping' });
  const f = dirForm('Add to a list', async () => {
    const items = what.value.split('\n').map((x) => x.trim()).filter(Boolean), list = name.value.trim();
    if (!items.length) return dirBad(what, 'Write what goes on it');
    if (!list) return dirBad(name, 'Which list?');
    await dirPost(`list ${JSON.stringify({ do: 'add', list, items })}`); toast(`${big(plural(items.length, 'thing'))} added`); return null;
  });
  f.show(dirField('list-what', 'What? One on each line', what), dirField('list-name', 'Which list', name), h('datalist', { id: 'list-names' }, dir.lists.map((l) => h('option', { value: big(l.list) })))); what.focus();
}
