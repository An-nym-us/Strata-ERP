// The menu of the website and the lists of pieces, whose lines are dragged into order (MenuLines.vue, menu-lines.js, LineList.vue), and
// what is said of the menu and of places to fill in before publishing (page-check.js). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-menu.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { h, nextTick, reactive } from 'vue'

import { createApp, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { beginWorld, drawn, editorFile, load, source, websiteSide, wholePart, withOpen } from './website-world.mjs'

const { MOST_ENTRIES, added, changed, landsBefore, mayStand, movedTo, rowsOf, saidOfMove, without } = await import(editorFile('menu-lines.js').href)
const { BLANKS, LEGAL_BLANKS, blank } = await import(editorFile('blanks.js').href)
const { PIECES } = await import(editorFile('blocks.js').href)
const { checkPage } = await import(editorFile('page-check.js').href)
const { NARROW } = await import(editorFile('menu-fields.js').href)

beforeEach(beginWorld)

// Something that nobody may write into, down to the last line.
const frozen = (thing) => {
  if (thing && typeof thing === 'object') {
    Object.values(thing).forEach(frozen)
    Object.freeze(thing)
  }
  return thing
}
const MENU = frozen([
  { id: 'a', title: 'Shop', to: '/site/shop' },
  { id: 'b', title: 'Visit', to: '', wide: true, list: [{ title: 'Hours', to: '/site#hours', text: 'When we are here', art: 'hills' }, { title: 'Map', to: '/site#map' }, { title: 'Team', to: '' }] },
  { id: 'c', title: 'Contact', to: '/site#contact' },
])
// "a b(b-0 b-1) c": the ids of a menu, those of lines in brackets. One that was made anew is "+".
const ID = (id) => (/^m\w{8,}$/u.test(id) ? '+' : id)
const shape = (menu) => menu.map(({ id, list }) => ID(id) + (list?.length ? `(${list.map((line) => ID(line.id || '-')).join(' ')})` : '')).join(' ')
const linesOf = (count) => Array.from({ length: count }, (_, at) => ({ title: `Line ${at}`, to: '/site' }))
const entriesOf = (count) => Array.from({ length: count }, (_, at) => ({ id: `e${at}`, title: `Entry ${at}`, to: '/site' }))
const top = (after = '') => ({ under: '', after })
const under = (key, after = '') => ({ under: key, after })

// ---- the sums ----

test('each line of a menu has a key of its own, its id where it has one, and reading gives nobody an id', () => {
  const keys = (menu) => rowsOf(menu).map(({ key, under: holder }) => (holder ? `${key}>${holder}` : key))
  assert.deepEqual(keys(MENU), ['a', 'b', 'b-0>b', 'b-1>b', 'b-2>b', 'c'])
  assert.deepEqual(keys([]), [])
  // Ids that are there twice, or are what another line would get.
  assert.deepEqual(keys([{ id: 'a', list: [{}, { id: 'a-0' }, { id: 'a-0' }, { id: 'b' }] }, { id: 'b', list: [{}, {}, { id: 'b-0' }] }]), ['a', 'a-1>a', 'a-0>a', 'a-2>a', 'a-3>a', 'b', 'b-1>b', 'b-2>b', 'b-0>b'])
  const longest = Number(/LongestId = (\d+)/u.exec(source('../../apps/studio/Members.h'))[1])
  const [, first, second] = rowsOf([{ id: 'm'.repeat(longest), list: [{}, {}] }])
  assert.deepEqual([first.key, second.key], [`${'m'.repeat(longest - 2)}-0`, `${'m'.repeat(longest - 2)}-1`], 'no longer than the server takes')
})

test('an entry and a line go to any place, and the lines get their keys as ids the first time', () => {
  const after = (key, place, menu = MENU) => shape(movedTo(menu, key, place))
  assert.deepEqual([after('c', top()), after('a', top('c')), after('b', top())], ['c a b(b-0 b-1 b-2)', 'b(b-0 b-1 b-2) c a', 'b(b-0 b-1 b-2) a c'], 'its lines go along')
  assert.deepEqual([after('b-2', under('b')), after('b-0', under('b', 'b-1')), after('b-0', under('b', 'b-2'))], ['a b(b-2 b-0 b-1) c', 'a b(b-1 b-0 b-2) c', 'a b(b-1 b-2 b-0) c'])
  assert.deepEqual([after('c', under('b')), after('c', under('b', 'b-2')), after('b-1', top()), after('b-1', top('b'))], ['a b(c b-0 b-1 b-2)', 'a b(b-0 b-1 b-2 c)', 'b-1 a b(b-0 b-2) c', 'a b(b-0 b-2) b-1 c'])
  const once = movedTo(MENU, 'b-2', under('b'))
  assert.deepEqual([shape(movedTo(once, 'b-1', under('b'))), shape(movedTo(once, 'b-2', under('b', 'b-1')))], ['a b(b-1 b-2 b-0) c', 'a b(b-0 b-1 b-2) c'], 'and keep them')
})

test('what only a line or only an entry holds goes when one becomes the other, and comes along between two lists', () => {
  const [, hours] = movedTo(MENU, 'b-0', top('a'))
  assert.deepEqual(hours, { id: 'b-0', title: 'Hours', to: '/site#hours' })
  const flat = frozen([{ id: 'x', title: 'Empty', to: '/site/x', wide: true, list: [] }, ...MENU])
  assert.deepEqual(movedTo(flat, 'x', under('b')).find(({ id }) => id === 'b').list[0], { id: 'x', title: 'Empty', to: '/site/x' })
  assert.deepEqual(movedTo(frozen([{ id: 'x' }, ...MENU]), 'x', under('b'))[1].list[0], { id: 'x', title: '', to: '' })
  const two = frozen([...MENU, { id: 'd', title: 'More', to: '', list: [{ id: 'd1', title: 'One', to: '' }] }])
  assert.deepEqual(movedTo(two, 'b-0', under('d', 'd1')).at(-1).list[1], { ...MENU[1].list[0], id: 'b-0' })
  assert.deepEqual(movedTo(MENU, 'b', top())[0].wide, true, 'an entry stays what it is')
})

test('an entry that led somewhere keeps its page as the first line, and leads there again once it has none', () => {
  const opened = movedTo(MENU, 'c', under('a'))
  const [entry] = opened
  assert.deepEqual([entry.to, entry.list.map(({ title, to }) => [title, to]), ID(entry.list[0].id)], ['/site/shop', [['Shop', '/site/shop'], ['Contact', '/site#contact']], '+'])
  assert.deepEqual([saidOfMove(MENU, 'c', under('a')), saidOfMove(MENU, 'c', under('b')), saidOfMove(MENU, 'c', top())], ['"Shop" opens a list now. Its own page stands first in it.', '', ''])
  assert.deepEqual([shape(movedTo(opened, 'b-0', under('a'))), saidOfMove(opened, 'b-0', under('a')), added(opened, 'a').said], ['a(b-0 + c) b(b-1 b-2)', '', ''], 'and no second time')
  const nowhere = frozen([{ id: 'n', title: 'Nowhere', to: '' }, ...MENU])
  assert.deepEqual([shape(movedTo(nowhere, 'c', under('n'))), saidOfMove(nowhere, 'c', under('n'))], ['n(c) a b(b-0 b-1 b-2)', ''])
  const empty = without(without(opened, 'c'), entry.list[0].id)
  assert.deepEqual([shape(empty), empty[0].to], ['a b(b-0 b-1 b-2)', '/site/shop'])
  assert.equal(shape(without(MENU, 'c')), 'a b(b-0 b-1 b-2)')
})

test('it is said that a line that comes out to the top loses its picture and its words, where it had some', () => {
  const lost = 'Its picture and words are only shown in a wide list. Undo brings them back.'
  assert.deepEqual([saidOfMove(MENU, 'b-0', top()), saidOfMove(MENU, 'b-1', top()), saidOfMove(MENU, 'b-0', under('b', 'b-1'))], [lost, '', ''])
  const only = (more) => saidOfMove([{ id: 'x', title: '', to: '', list: [{ title: '', to: '', ...more }] }], 'x-0', top())
  assert.deepEqual([only({ art: 'bike' }), only({ text: 'A' }), only({ art: '', text: '' })], [lost, lost, ''])
})

test('a full list, a full menu and an entry with lines of its own take no other, and say why', () => {
  const most = Number(/MostEntries = (\d+)/u.exec(source('../../apps/website/Content.cpp'))[1])
  assert.deepEqual([MOST_ENTRIES, NARROW.most], [most, 24])
  const holding = (count) => frozen([{ id: 'x', title: 'Full', to: '', list: linesOf(count) }, { id: 'y', title: 'Other', to: '' }])
  assert.deepEqual([mayStand(holding(23), 'y', under('x')), mayStand(holding(24), 'y', under('x'))], [true, '"Full" is full.'])
  assert.equal(mayStand(holding(24), 'x-0', under('x', 'x-5')), true, 'within it one is moved all the same')
  const many = (count) => frozen([{ id: 'x', title: 'More', to: '', list: linesOf(1) }, ...entriesOf(count - 1)])
  assert.deepEqual([mayStand(many(29), 'x-0', top()), mayStand(many(30), 'x-0', top()), mayStand(many(30), 'e1', top())], [true, 'The menu is full: it holds 30 entries.', true])
  assert.deepEqual([mayStand(MENU, 'b', under('a')), mayStand(MENU, 'b', top('c')), mayStand(MENU, 'b-0', under('a')), mayStand([{ id: 'x', list: [] }, { id: 'y' }], 'x', under('y'))], ['"Visit" opens to more, so it cannot stand under another entry. Take its lines out first.', true, true, true])
})

test('a row is changed, taken away and added, and one that is gone is not found', () => {
  assert.deepEqual([changed(MENU, 'b-1', { title: 'Way' })[1].list[1], changed(MENU, 'a', { title: 'Buy' })[0]], [{ id: 'b-1', title: 'Way', to: '/site#map' }, { ...MENU[0], title: 'Buy' }])
  assert.equal(changed(MENU, 'gone', { title: 'x' }), null)
  assert.deepEqual([shape(without(MENU, 'b')), shape(without(MENU, 'b-1')), shape(without(MENU, 'gone'))], ['a c', 'a b(b-0 b-2) c', 'a b(b-0 b-1 b-2) c'])
  const entry = added(MENU)
  assert.deepEqual([entry.menu.at(-1), entry.said, entry.menu.length], [{ id: entry.key, title: 'New entry', to: '/site' }, '', 4])
  const line = added(MENU, 'b')
  assert.deepEqual([line.menu[1].list.at(-1), line.said, shape(line.menu)], [{ id: line.key, title: 'One more', to: '' }, '', 'a b(b-0 b-1 b-2 +) c'])
  const first = added(MENU, 'a')
  assert.deepEqual([first.menu[0].list.map(({ title }) => title), first.said], [['Shop', 'One more'], '"Shop" opens a list now. Its own page stands first in it.'])
})

test('where a row lands is told by the row it comes before', () => {
  const rows = rowsOf(MENU)
  assert.deepEqual([top(), top('a'), top('b'), top('c'), under('b'), under('b', 'b-1'), under('b', 'b-2'), under('c')].map((place) => landsBefore(rows, place)), [0, 1, 5, 6, 2, 4, 5, 6])
})

test('the menu that dragging makes is the one the server is asked about in WebsiteContentTests.cpp', () => {
  const steps = [['b-0', top('a')], ['c', under('b', 'b-1')], ['b-2', under('a')], ['b-0', top()]]
  const made = steps.reduce((menu, [key, place]) => movedTo(menu, key, place), MENU)
  const [, written] = /DraggedMenu = R"\(([^\n]*)\)"/u.exec(source('WebsiteContentTests.cpp'))
  assert.deepEqual(JSON.parse(JSON.stringify(made), (key, value) => (key === 'id' && ID(value) === '+' ? 'own-page' : value)), JSON.parse(written))
})

// ---- drawn ----

// A draft with undo.
const remembering = (content) => {
  const draft = reactive({ content, done: [], undone: [], ready: true, history: [], published: {} })
  draft.change = (now) => {
    draft.done.push(draft.content)
    draft.content = now
  }
  draft.undo = () => (draft.content = draft.done.pop())
  return draft
}
const all = (node) => [node, ...(node.children || []).flatMap(all)]
const isGiven = (name, value) => (node) => node.given?.[name] === value
const HIGH = 30
// The lists of a drawn part as a browser lays them out: each row 30 high, one under another 22 further in.
function layOut(holder) {
  holder.closest = () => null
  holder.querySelectorAll = () => all(holder).filter((node) => node.given?.['data-line'] !== undefined).map((node, nth) => {
    const box = { top: HIGH * nth, bottom: HIGH * (nth + 1), left: node.given['data-under'] ? 22 : 0, right: 300 }
    return { dataset: { line: String(node.given['data-line']), under: node.given['data-under'] || '' }, getBoundingClientRect: () => box, querySelector: () => ({ focus: () => (globalThis.focusedOn = node.given['data-line']) }) }
  })
  holder.getBoundingClientRect = () => ({ top: 0, bottom: HIGH * holder.querySelectorAll().length, left: 0, right: 300 })
}
// What can be done with the rows of a drawn part by hand: `grip(key)`, `hold(key, x, y)`, which gives what letGo() lets go, and `press`.
function handOf(part, holder) {
  layOut(holder)
  globalThis.getComputedStyle = () => ({ direction: 'ltr' })
  const rowOf = (key) => all(holder).find((node) => String(node.given?.['data-line']) === String(key))
  const grip = (key) => all(rowOf(key)).find(isGiven('class', 'st-grip'))
  const order = () => holder.querySelectorAll().map(({ dataset }) => dataset.line).join(' ')
  const marks = () => holder.children.filter(({ given, tag }) => tag && !given?.['data-line']).length
  return {
    rowOf,
    grip,
    order,
    async hold(key, x, y) {
      grip(key).given.onPointerdown({ clientX: 0, clientY: 0 })
      const [, { move, drop, end }] = globalThis.taken.pop()
      move({ clientX: x, clientY: y })
      await nextTick()
      const seen = marks()
      return { seen, async letGo() {
        drop()
        end()
        await nextTick()
        return order()
      } }
    },
    async press(key, name) {
      const event = { key: name, preventDefault() {}, stopPropagation() {} }
      grip(key).given.onKeydown(event)
      await nextTick()
      await nextTick()
      return order()
    },
  }
}
const FieldAsked = {
  inheritAttrs: false,
  props: { field: Object, of: Object, everywhere: Boolean },
  emits: ['set'],
  render() {
    return h('i', { asks: this.field.key, says: this.of[this.field.key], set: (more, key) => this.$emit('set', { more, key }), field: this.$attrs['data-field'] })
  },
}
const SHARED = { header: { name: 'Fernhill' }, menu: MENU, notice: {}, footer: [] }
const PAGES = [{ id: 1, name: 'Front', path: '', is_published: true }, { id: 2, name: 'Shop', path: 'shop', is_published: true }, { id: 3, name: 'About us', path: 'about', is_published: false }]
async function menuOf(menu = MENU, given = { inPanel: true }) {
  const site = await websiteSide({ ...SHARED, menu }, remembering)
  Object.assign(site, { pages: PAGES, picked: { part: 'header', entry: '' } })
  const part = await drawn('MenuLines.vue', withOpen(site, given), {}, { PieceField: FieldAsked })
  const hand = handOf(part, part.find(isGiven('class', 'ws-lines')))
  const asked = (key) => all(hand.rowOf(key)).filter((node) => node.given?.asks)
  const button = (words, around = null) => (around ? all(hand.rowOf(around)).find((node) => node.tag === 'button' && textOf(node).includes(words)) : part.find((node) => node.tag === 'button' && textOf(node).includes(words)))
  return { ...hand, site, part, button, asks: (key) => asked(key).map(({ given: { asks } }) => asks).join(' '), field: (key, name) => asked(key).find(({ given: { asks } }) => asks === name).given, now: () => shape(site.draft.shared.content.menu) }
}

test('the menu stands as one list of rows, each with a grip, and only looking at it changes nothing', async () => {
  const { part, order, rowOf, asks, field, button, site, grip } = await menuOf()
  assert.equal(order(), 'a b b-0 b-1 b-2 c')
  assert.deepEqual([asks('a'), asks('b'), asks('b-0'), field('b-0', 'title').field, field('a', 'to').field], ['title to', 'title wide', 'title to text art', null, 'to'])
  assert.deepEqual([rowOf('b-0').given['data-of'], rowOf('a').given['data-of'], rowOf('b-0').given['data-under']], ['b', 'a', 'b'])
  assert.match(part.says(), /Drag by the dots\. Further in puts one under another\./u)
  assert.deepEqual([grip('b-1').given['aria-label'], Boolean(button('One more under it', 'a')), button('One more under it', 'b-0')], ['Move Map. The arrow keys move it.', true, undefined])
  assert.deepEqual([site.draft.shared.content.menu, site.draft.done.length, part.says().includes('Menu'), part.wrong()], [MENU, 0, false, []])
  const alone = await menuOf([MENU[0]])
  assert.deepEqual([all(alone.rowOf('a')).find(isGiven('class', 'st-grip')), alone.part.says().includes('Drag by')], [undefined, false], 'one alone has nowhere to go')
  const two = await menuOf([MENU[0], { id: 'n', title: '', to: '' }])
  assert.equal(two.grip('n').given['aria-label'], 'Move No words yet. The arrow keys move it.')
  const narrow = await menuOf([{ ...MENU[1], wide: false }])
  assert.deepEqual([narrow.asks('b-0'), Boolean(narrow.grip('b')), narrow.part.says().includes('Drag by')], ['title to', true, false])
  const inWindow = await menuOf(MENU, {})
  assert.ok(inWindow.part.says().includes('Menu'), 'the window with the pages has no heading of its own for it')
})

test('a row is dragged behind another or under it, a mark shows where, and one step takes it back', async () => {
  const { hold, now, site, part } = await menuOf()
  const far = await hold('c', 40, 30)
  assert.deepEqual([far.seen, now()], [1, 'a b(- - -) c'], 'nothing is moved before it is let go')
  const rows = await far.letGo()
  assert.equal(rows, `a ${site.draft.shared.content.menu[0].list[0].id} c b b-0 b-1 b-2`)
  assert.deepEqual([now(), globalThis.said, site.draft.done.length], ['a(+ c) b(b-0 b-1 b-2)', ['"Shop" opens a list now. Its own page stands first in it.'], 1])
  assert.equal(globalThis.saidAs, 'ok', 'nothing went wrong')
  site.draft.undo()
  assert.deepEqual([now(), site.draft.done.length], ['a b(- - -) c', 0])
  await nextTick()
  const last = await hold('a', 5, 180)
  assert.deepEqual([last.seen, await last.letGo()], [1, 'b b-0 b-1 b-2 c a'])
  const nowhere = await hold('b', 40, 180)
  assert.deepEqual([nowhere.seen, await nowhere.letGo()], [0, 'b b-0 b-1 b-2 c a'], 'one with lines cannot stand under another')
  assert.deepEqual([globalThis.said.length, part.wrong()], [1, []])
})

test('the arrow keys move a row, its grip keeps the focus, and readers hear where it stands', async () => {
  const { press, part, now } = await menuOf()
  assert.equal(await press('c', 'ArrowRight'), 'a b b-0 b-1 b-2 c')
  assert.deepEqual([now(), globalThis.focusedOn, /Contact stands under Visit now\./u.test(part.says())], ['a b(b-0 b-1 b-2 c)', 'c', true])
  assert.equal(await press('b-0', 'ArrowLeft'), 'a b b-1 b-2 c b-0')
  assert.deepEqual(globalThis.said, ['Its picture and words are only shown in a wide list. Undo brings them back.'])
  await press('b', 'ArrowRight')
  assert.deepEqual([globalThis.said.at(-1), now()], ['"Visit" opens to more, so it cannot stand under another entry. Take its lines out first.', 'a b(b-1 b-2 c) b-0'])
})

test('one more entry stands open, is picked on the page from the panel alone, and there is an end to them', async () => {
  const isOpen = ({ rowOf }, key) => all(rowOf(key)).find(({ tag }) => tag === 'details').given.open
  const menu = await menuOf()
  menu.button('One more entry').given.onClick()
  await nextTick()
  const { id } = menu.site.draft.shared.content.menu.at(-1)
  assert.deepEqual([isOpen(menu, id), isOpen(menu, 'a'), menu.site.picked], [true, false, { part: 'header', entry: id }])
  menu.site.picked = { part: 'header', entry: 'b' }
  await nextTick()
  assert.equal(isOpen(menu, 'b'), true, 'as is one that is picked on the page')
  menu.button('One more under it', 'b').given.onClick()
  await nextTick()
  const line = menu.site.draft.shared.content.menu[1].list.at(-1)
  assert.deepEqual([isOpen(menu, line.id), menu.site.picked.entry], [true, 'b'])
  const inWindow = await menuOf(MENU, {})
  inWindow.site.picked = null
  inWindow.button('One more entry').given.onClick()
  await nextTick()
  assert.deepEqual([inWindow.site.picked, inWindow.now()], [null, 'a b(- - -) c +'])
  const ends = async (count) => (await menuOf(entriesOf(count))).button('One more entry').given.disabled
  const linesEnd = async (count) => (await menuOf([{ id: 'x', title: 'x', to: '', list: linesOf(count) }])).button('One more under it', 'x').given.disabled
  assert.deepEqual([await ends(29), await ends(30), await linesEnd(23), await linesEnd(24)], [false, true, false, true])
})

test('what is typed or chosen for a row lands in it wherever it stands by then, and nowhere once it is gone', async () => {
  const { field, press, site, rowOf, now, asks } = await menuOf()
  const { set } = field('b-1', 'art')
  await press('b-1', 'ArrowDown')
  await press('b-0', 'ArrowDown')
  set({ art: 'bike' })
  assert.deepEqual([now(), site.draft.shared.content.menu[1].list.map(({ art }) => art || '')], ['a b(b-2 b-0 b-1) c', ['', 'hills', 'bike']])
  field('a', 'title').set({ title: 'Buy' }, 'title')
  assert.equal(site.draft.shared.content.menu[0].title, 'Buy')
  await nextTick()
  all(rowOf('b-1')).find(isGiven('title', 'Remove')).given.onClick()
  const steps = site.draft.done.length
  // Before the row is gone from the page too.
  set({ art: 'hills' })
  set({ to: '/site/about' })
  await nextTick()
  assert.deepEqual([now(), site.draft.done.length], ['a b(b-2 b-0) c', steps])
  field('b', 'wide').set({ wide: false })
  await nextTick()
  assert.equal(asks('b-0'), 'title to')
})

test('what is typed for one row is one step of undo, and for another its own', async () => {
  const keys = []
  const { field, site } = await menuOf()
  const { change } = site.draft
  site.draft.change = (next, key) => {
    keys.push(key)
    change(next, key)
  }
  field('a', 'title').set({ title: 'B' }, 'title')
  field('b-0', 'title').set({ title: 'H' }, 'title')
  field('a', 'to').set({ to: '/site' })
  assert.deepEqual(keys, ['title a', 'title b-0', ''])
})

test('a new entry takes the name of the page it is made to lead to, and one that was named keeps its own', async () => {
  const { field, site } = await menuOf([{ id: 'n', title: 'New entry', to: '/site', list: [] }, { id: 'o', title: 'Own', to: '' }, { id: 'l', title: 'L', to: '', list: [{ title: 'One more', to: '' }, { title: 'One more', to: '' }] }])
  field('n', 'to').set({ to: '/site/about' })
  field('o', 'to').set({ to: '/site/about' })
  field('l-0', 'to').set({ to: '/site/shop' })
  field('l-1', 'to').set({ to: 'https://example.com' })
  const { menu: [first, second, { list }] } = site.draft.shared.content
  assert.deepEqual([first, second, ...list].map(({ title }) => title), ['About us', 'Own', 'Shop', 'One more'])
})

test('a row says why it leads nobody', async () => {
  const { rowOf, site } = await menuOf([
    { id: 'a', title: 'Shop', to: '/site/shop' }, { id: 'b', title: 'Gone', to: '/site/gone' }, { id: 'c', title: 'Hidden', to: '/site/about' }, { id: 'd', title: 'None', to: '' },
    { id: 'e', title: 'More', to: '/site/gone', list: [{ title: 'Line', to: '' }, { title: 'Part', to: '#s1' }, { title: 'Foot', to: '#f1' }, { title: 'App', to: '/site/tickets/4' }] },
  ])
  const troubles = () => ['a', 'b', 'c', 'd', 'e', 'e-0', 'e-1', 'e-2', 'e-3'].map((key) => textOf(all(rowOf(key)).find(isGiven('class', 'ws-trouble')) || {}).trim())
  assert.deepEqual(troubles(), ['', 'Leads to a page that does not exist', 'Leads to "About us", which nobody sees yet', 'Leads nowhere', '', '', 'Leads to a section that is not here', 'Leads to a section that is not here', 'Leads to a page that does not exist'])
  site.draft.page.content = { sections: [{ id: 's1', items: [] }] }
  site.setShared({ footer: [{ id: 'f1', items: [] }] })
  site.kit.addresses = ['tickets']
  await nextTick()
  assert.deepEqual(troubles().slice(6), ['', '', ''])
  site.page = PAGES.find(({ path }) => path === 'about')
  await nextTick()
  assert.equal(troubles()[2], '', 'the page that is open is published with it')
})

// ---- the lists of pieces ----

// The small button for a sign, `choose` being a choice in its window.
const SignAsked = {
  inheritAttrs: false,
  props: { label: String, modelValue: String, small: Boolean },
  emits: ['update:modelValue'],
  render() {
    return h('i', { asks: 'sign', label: this.label, small: this.small, says: this.modelValue, choose: (name) => this.$emit('update:modelValue', name) })
  },
}
// A list of a piece whose lines are what is given, as the panel holds it.
async function listOf(field, lines, parts = {}) {
  const props = reactive({ field, modelValue: lines, onEdit: ({ lines: next }) => (props.modelValue = next) })
  const part = await wholePart('LineList.vue', {}, parts)
  const root = {}
  const app = createApp({ render: () => h(part, props) })
  app.config.globalProperties.t = (words) => words
  const wrong = watchDrawing(app)
  app.mount(root)
  const [, holder] = all(root).filter(isGiven('class', 'ws-lines'))
  return { ...handOf(root, holder), props, wrong, titles: () => props.modelValue.map(({ title }) => title).join(' '), says: () => textOf(root) }
}

test('the lines of a piece are dragged from the first place to the last and back, and their names go with them', async () => {
  const { hold, press, order, titles, props, wrong, says } = await listOf(PIECES.ticks.fields[0], ['a', 'b', 'c'].map((title) => ({ title })))
  const [a, b, c] = order().split(' ')
  const last = await hold(a, 10, 89)
  assert.deepEqual([last.seen, await last.letGo(), titles()], [1, `${b} ${c} ${a}`, 'b c a'])
  const first = await hold(a, 10, 1)
  assert.deepEqual([first.seen, await first.letGo(), titles()], [1, `${a} ${b} ${c}`, 'a b c'])
  assert.deepEqual([await press(b, 'ArrowDown'), titles(), String(globalThis.focusedOn)], [`${a} ${c} ${b}`, 'a c b', b])
  assert.match(says(), /b is number 3 of 3 now\./u)
  assert.deepEqual([await press(b, 'Home'), titles(), await press(c, 'ArrowRight')], [`${b} ${a} ${c}`, 'b a c', `${b} ${a} ${c}`], 'none stands under another')
  assert.deepEqual([await press(b, 'ArrowDown'), titles()], [`${a} ${b} ${c}`, 'a b c'], 'and one step is one step')
  props.modelValue = [{ title: 'a' }]
  await nextTick()
  assert.equal(says().includes('Move'), false)
  assert.deepEqual(wrong(), [])
})

test('a line with a sign has a small button for it before its box, and one without has none', async () => {
  const signsOf = async (type) => {
    const { props, rowOf, order, wrong } = await listOf(PIECES[type].fields.find(({ kind }) => kind === 'list'), [{ title: 'a', icon: 'cup' }, { title: 'b' }], { IconChoice: SignAsked })
    const signs = () => order().split(' ').map((key) => all(rowOf(key)).find(isGiven('asks', 'sign'))?.given)
    return { props, signs, wrong }
  }
  const { props, signs, wrong } = await signsOf('ticks')
  assert.deepEqual(signs().map(({ label, small, says }) => [label, small, says]), [['Sign', true, 'cup'], ['Sign', true, '']])
  signs()[1].choose('star')
  await nextTick()
  assert.deepEqual(props.modelValue, [{ title: 'a', icon: 'cup' }, { title: 'b', icon: 'star' }])
  signs()[0].choose('')
  await nextTick()
  assert.deepEqual([JSON.stringify(props.modelValue), wrong()], ['[{"title":"a"},{"title":"b","icon":"star"}]', []])
  assert.deepEqual((await signsOf('questions')).signs(), [undefined, undefined])
})

test('a list with one line has no grip, and a second one gives both theirs', async () => {
  const { grip, order, props } = await listOf(PIECES.ticks.fields[0], [{ title: 'a' }])
  const grips = () => order().split(' ').map((key) => Boolean(grip(key)))
  assert.deepEqual(grips(), [false])
  props.modelValue = [{ title: 'a' }, { title: 'b' }]
  await nextTick()
  assert.deepEqual(grips(), [true, true])
})

test('a question dragged above the one it waits for is always asked from then on, and that is said', async () => {
  const form = PIECES.form.fields.find(({ key }) => key === 'list')
  const { hold, order, props } = await listOf(form, [{ title: 'Size', key: 'a', kind: 'one', choices: 'S\nL' }, { title: 'Colour', kind: 'line', if_key: 'a', if_what: 'L' }])
  const { setLines } = (await load('PieceField.vue')).setup({ field: form, get of() {
    return { list: props.modelValue }
  } }, { emit: (_, { more }) => (props.modelValue = more.list) })
  props.onEdit = ({ lines, key }) => setLines(lines, key)
  const [, colour] = order().split(' ')
  await (await hold(colour, 10, 1)).letGo()
  assert.deepEqual([props.modelValue.map(({ title, if_key: key }) => [title, key]), globalThis.said.length], [[['Colour', undefined], ['Size', undefined]], 1])
  assert.match(globalThis.said[0], /always asked now: Colour$/u)
})

// ---- before publishing ----

const lookAt = (more) => checkPage({ sections: [], footer: [], pages: PAGES, nameOf: ({ type }) => `The ${type}`, ...more }).map(({ said, ...where }) => [said, where])
const saidOf = (more) => lookAt(more).map(([said]) => said)

test('before publishing it is said which entry of the menu nobody sees, and which leads nowhere', () => {
  const found = (...menu) => lookAt({ above: { menu } })
  assert.deepEqual(found({ id: 'x', title: '', to: '/site/gone' }, { id: 'y', title: ' ', to: '', list: [{ title: 'A', to: '/site/gone' }] }), ['x', 'y'].map((entry) => ['A menu entry has no words, so nobody sees it.', { icon: 'menu', part: 'header', entry }]))
  assert.deepEqual(found({ id: 'x', title: 'Shop', to: '' }, { id: 'y', title: 'More', to: '', list: [{ title: 'A', to: '' }] }), [['"Shop" in the menu leads nowhere.', { icon: 'menu', part: 'header', entry: 'x' }]])
  const line = (more, wide = false) => found({ id: 'x', title: 'More', to: '/site/gone', wide, list: [{ to: '/site/gone', ...more }] }).map(([said]) => said)
  const [unseen, dead] = ['A line under "More" in the menu has no words, so nobody sees it.', '"No words yet" in the menu leads to a page that does not exist.']
  assert.deepEqual([line({ title: '' }), line({ title: ' ', art: 'bike', text: 'a' }), line({ art: 'bike' }, true), line({ text: 'a' }, true), line({ text: ' ', art: '' }, true)], [[unseen], [unseen], [dead], [dead], [unseen]])
  assert.deepEqual([saidOf({}), found({ id: 'a', title: 'Shop', to: '/site/shop' })], [[], []])
})

test('a sign that leads somewhere says where, or it is told', () => {
  const said = (more) => saidOf({ sections: [{ id: 's', items: [{ id: 't', type: 'title', size: 'big' }, { id: 'i', type: 'icon', icon: 'star', to: '/site', ...more }] }] })
  const told = ['The icon leads somewhere, but nothing says where. Say what it means.']
  assert.deepEqual([said({}), said({ alt: ' ' }), said({ alt: 'Our shop' }), said({ to: '' }), said({ icon: '' }), said({ type: 'badge' })], [told, told, [], [], [], []])
})

test('social links that have no address yet are named, and those that have one are not', () => {
  const said = (...list) => lookAt({ sections: [{ id: 's', items: [{ id: 't', type: 'title', size: 'big' }, { id: 'n', type: 'social', list }] }] })
  const at = { icon: 'link', section: 's', item: 'n' }
  assert.deepEqual(said({ site: 'Instagram', to: '' }, { site: 'Facebook', to: 'https://example.com/us' }, { site: 'YouTube' }), [['The social lead nowhere yet. Say the address of: Instagram, YouTube', at]])
  assert.deepEqual(said({ site: 'Other', to: ' ' }, { site: 'Other', title: 'Our forum' }), [['The social lead nowhere yet. Say the address of: Somewhere else, Our forum', at]])
  assert.deepEqual([said({ site: 'Facebook', to: 'https://example.com/us' }), said()], [[], []])
})

test('what leads to the page that is open is no trouble, as that is published with it, but what leads to another hidden one is', () => {
  const sections = [{ id: 's', items: [{ id: 't', type: 'title', size: 'big' }, { id: 'b', type: 'button', to: '/site/about' }] }]
  const above = { menu: [{ id: 'm', title: 'About', to: '/site/about' }] }
  const { id } = PAGES.find(({ path }) => path === 'about')
  assert.deepEqual(saidOf({ sections, above, open: id }), [])
  assert.deepEqual(saidOf({ sections, above, open: id + 100 }), ['"About" in the menu leads to "About us", which nobody sees yet.', 'The button leads to "About us", which nobody sees yet.'])
})

test('what is still to be filled in is told once for the page, with the first three, and once for what every page shares', () => {
  const [one, two, three, four] = BLANKS
  const words = (id, ...blanks) => ({ id, type: 'words', text: blanks.map((said) => ({ t: `Here: ${said}` })) })
  const page = (...items) => [{ id: 's0', items: [{ id: 't', type: 'title', size: 'big' }] }, { id: 's', items }]
  const at = { icon: 'pen', section: 's', item: 'i' }
  assert.deepEqual(lookAt({ sections: page(words('h', '[1]', '[Something else]'), words('i')) }), [], '"[1]" is no place to fill in')
  assert.deepEqual(lookAt({ sections: page(words('h'), words('i', blank(one), blank(one))) }), [[`One place is still to be filled in: ${one}`, at]])
  assert.deepEqual(lookAt({ sections: page(words('i', blank(one), blank(two), blank(three))) }), [[`3 places are still to be filled in: ${one}, ${two}, ${three}`, at]])
  assert.deepEqual(lookAt({ sections: page(words('i', blank(one), blank(two), blank(three), blank(four))) }), [[`4 places are still to be filled in: ${one}, ${two}, ${three} …`, at]])
  assert.deepEqual(lookAt({ sections: page(words('i', blank(LEGAL_BLANKS[0]))) }), [[`One place is still to be filled in: ${LEGAL_BLANKS[0]}`, at], ['Have somebody who knows the law read this page.', at]])
  assert.deepEqual(lookAt({ sections: [...page(), { id: 'n', name: blank(one), items: [] }] })[0][1], { icon: 'pen', section: 'n', item: '' })
})

test('a place to fill in that every page shares is told with where the panel has it', () => {
  const [one] = BLANKS
  const entry = { id: 'm', title: blank(one), to: '/site' }
  const footer = [{ id: 'f', items: [{ id: 'w', type: 'words', text: [{ t: blank(one) }] }] }]
  const place = (above, more = {}) => lookAt({ above, ...more }).map(([said, { icon, ...where }]) => [said === `In the header or footer there is still something to fill in: ${one}`, icon, where])
  assert.deepEqual(place({ header: { name: blank(one) } }), [[true, 'pen', { part: 'header', entry: '' }]])
  assert.deepEqual(place({ menu: [{ id: 'l', title: 'A', to: '/site' }, entry], header: { name: blank(one) } }), [[true, 'pen', { part: 'header', entry: 'm' }]])
  assert.deepEqual(place({ notice: { title: blank(one) } }), [[true, 'pen', { part: 'notice', entry: '' }]])
  assert.deepEqual(place({ copyright: blank(one) }), [[true, 'pen', { part: 'footer', entry: '' }]])
  assert.deepEqual(place({}, { footer }), [[true, 'pen', { section: 'f', item: 'w' }]])
  assert.deepEqual(place({ header: { name: 'Fernhill' }, texts: { de: { [blank(one)]: 'x' } }, theme: { name: blank(one) } }), [], 'translations of what was there before do not count')
})
