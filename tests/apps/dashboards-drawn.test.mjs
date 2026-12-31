// Tests the parts of a dashboard of Studio as they are drawn (apps/studio/editor/src/dashboards), with their real templates on a page of
// plain nodes: what the keys do in the row of filters and in its window, when a tile asks and which of its answers it shows, what a
// table and a number worked out of others look like, and what the page and the canvas begin with. The server is pretended. Run by itself:
//   node --import ./client/tests/client-loader.mjs --test tests/apps/dashboards-drawn.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { afterEach, beforeEach, mock, test } from 'node:test'
import { h, reactive, shallowReactive } from 'vue'

import { createApp, textOf } from '../../client/tests/drawing.js'
import { doTimes, passTurns, rememberValues } from '../../client/tests/waiting.js'

const nobodyListens = { addEventListener() {}, removeEventListener() {} }
Object.assign(globalThis, {
  localStorage: { getItem: () => null, setItem() {} }, // the client reads its language as it starts
  matchMedia: () => ({ matches: true, ...nobodyListens }), // nothing moves: a number is there at once
  getComputedStyle: () => ({ direction: 'ltr' }),
  requestAnimationFrame: () => 0,
  cancelAnimationFrame() {},
  ...Object.fromEntries(['Document', 'ShadowRoot'].map((name) => [name, function NotHere() {}])), // a box asks whether the page has the keys
})
const { api, session } = await import('@client/server/api.js')
const { setFormats } = await import('@client/server/moments.js')
const { inTurn } = await import('@client/shared/in-turn.js')
const { forgetFields } = await import('@client/shared/exchange.js')
const { state } = await import('@client/shared/store.js')
const load = (name) => import(`../../apps/studio/editor/src/${name}`)
const { giveSide } = await load('kit/own-side.js')
const { chosenFrom } = await load('dashboards/chosen.js')
const { fewAtOnce } = await load('dashboards/reading.js')
const { default: AddTile } = await load('dashboards/AddTile.vue')
const { default: TableTile } = await load('dashboards/TableTile.vue')
const [{ default: DashboardCanvas }, { default: DashboardFilters }, { default: DashboardGrid }, { default: DashboardPage }, { default: DashboardTile }, { default: FilterWindow }] = await Promise.all(['Canvas', 'Filters', 'Grid', 'Page', 'Tile'].map((name) => load(`dashboards/Dashboard${name}.vue`)).concat(load('dashboards/FilterWindow.vue')))

// A window over the page needs a browser: here it stands where it is asked for.
FilterWindow.components.DialogBox = {
  name: 'WindowOfTest',
  props: { title: String },
  emits: ['close'],

  setup(_props, { emit, expose, slots }) {
    expose({})
    return () => h('section', { role: 'dialog', onBeside: () => emit('close') }, slots.default()) // a press beside it closes it
  },
}
AddTile.components.DialogBox = FilterWindow.components.DialogBox
// The records that are chosen, each with a cross.
FilterWindow.components.Many2manyTags = {
  name: 'RecordsOfTest',
  props: { field: Object, modelValue: Array },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    return () => props.modelValue.map((id) => h('button', { onClick: () => emit('update:modelValue', props.modelValue.filter((one) => one !== id)) }, `without ${id}`))
  },
}

const TODAY = Date.parse('2026-12-24T00:00:00Z')
const DAY = 86400000
const fieldOf = (name, type, more = {}) => ({ name, type, label: name, sortable: true, searchable: true, ...more })
const FIELDS = [fieldOf('day', 'date', { label: 'Day' }), fieldOf('state', 'selection', { selection: [{ value: 'sale', label: 'Sold' }] }), fieldOf('note', 'char'), fieldOf('buyer_id', 'many2one', { model: 'res.partner', label: 'Buyer' })]
const WHEN = { id: 'fwhen', kind: 'date', name: 'When' }
const WORD = { id: 'fword', kind: 'text', name: 'Word' }
const BUYER = { id: 'fbuyer', kind: 'link', model: 'res.partner', name: 'Buyer' }
const NUMBER = { id: 'n1', type: 'number', model: 'sale.order', title: 'Sold', col: 1, row: 1, span: 3, rows: 3 }
const monthOf = (value = 'month') => ({ kind: 'date', field: 'day', value, words: value })

const asked = [] // the questions the server got: { domain, signal, answer(number), fail() }
const putBack = rememberValues(globalThis, 'window', 'location', 'document', 'fetch', 'ResizeObserver')
const opened = new Set() // what closes each part that is drawn
// Also after a test that failed: a page left open would keep its clock, and a question nobody answers its place among the few that are
// asked at once. When one is let go of, the next one that waits may be asked.
afterEach(async () => {
  opened.forEach((close) => close())
  await doTimes(5, () => {
    asked.splice(0).forEach((one) => one.fail())
    return passTurns(5)
  })
  mock.reset()
  putBack()
})
beforeEach(() => {
  Object.assign(globalThis, {
    window: { ...nobodyListens },
    location: { hash: '#/s/studio.dashboard.3' },
    document: { documentElement: { dataset: {} }, body: {}, activeElement: null, hidden: false },
  })
  Object.assign(state, { menus: [], names: { 'res.partner': { 14: 'Ada', 15: 'Bo' } } })
  session.user = { uid: 7, name: 'Anna', companies: [{ id: 1 }] }
  setFormats({ tz: 'UTC' })
  forgetFields()
  api.model = (model, action, body, _quiet, signal) => (action === 'fields_get' ? Promise.resolve({ fields: FIELDS }) : new Promise((done, fail) => {
    asked.push({ domain: body.domain, signal, answer: (number) => done({ groups: [[number]] }), fail: () => fail(new Error('no connection')) })
  }))
})

const all = (node) => [node, ...(node.children || []).flatMap(all)]
const wordsOf = (node) => textOf(node).replace(/\s+/gu, ' ').trim()
const isOf = (node, name) => String(node.given?.class || '').split(' ').includes(name)
// Draws a part with these props, which may change afterwards. What Vue says while it draws fails the test, once it is closed.
async function drawn(part, props, around = () => {}) {
  const page = { getRootNode: () => page }
  const said = []
  const app = createApp({
    name: 'PageOfTest',

    setup(_props, { expose }) {
      expose({})
      around()
      return () => h(part, { ...props })
    },
  })
  Object.assign(app.config, { warnHandler: (words) => said.push(words) })
  app.mount(page)
  const close = () => opened.delete(close) && app.unmount()
  opened.add(close)
  await passTurns(20)
  const does = async (work) => {
    const given = work()
    await passTurns(20)
    return given
  }
  const one = (holds, what) => {
    const found = all(page).filter(holds)
    assert.equal(found.length, 1, `${what} in: ${wordsOf(page)}`)
    return found[0]
  }
  const button = (words) => one((node) => node.tag === 'button' && [wordsOf(node), node.given['aria-label']].includes(words), words)
  return {
    does,
    button,
    ofClass: (name) => one((node) => isOf(node, name), name),
    ofTag: (tag) => all(page).filter((node) => node.tag === tag),
    has: (name) => all(page).some((node) => isOf(node, name)),
    words: () => wordsOf(page),
    press: (words) => does(() => button(words).given.onClick({})),
    change: (more) => does(() => Object.assign(props, more)),
    close() {
      close()
      assert.deepEqual(said, [])
    },
  }
}
// Lets a node find what is in it and around it, as a browser's does, and says in `focused` when it gets the keys.
function asInBrowser(node, focused, name) {
  const root = node.getRootNode()
  Object.assign(node, {
    querySelector: (selector) => all(node).find((one) => isOf(one, selector.slice(1))),
    closest: (selector) => all(root).find((one) => selector === `[role=${one.given?.role}]` && all(one).includes(node)),
    focus: () => focused.push(name),
  })
}

// ---- the row of filters and its window ----

// The row, which gives back what is chosen a moment later, as the address does.
async function rowOf(filters, query = '', part = DashboardFilters) {
  const said = []
  const props = shallowReactive({ filters, chosen: chosenFrom(query, filters), items: [], today: TODAY, onChoose: (what) => said.push(what), onClear: () => said.push('clear') })
  return { said, props, row: await drawn(part, props) }
}

test('a word that is typed and ended with Enter is said once, for its filter, and nothing else comes of the key', async () => {
  const { said, row } = await rowOf([WORD])
  await row.press('Word: All')
  const [box] = row.ofTag('input')
  const key = {
    key: 'Enter',
    prevented: 0,

    preventDefault() {
      key.prevented += 1
    },
  }
  await row.does(() => {
    box.given['onUpdate:modelValue'](' oak ')
    box.given.onKeydown(key)
    box.given.onChange({}) // a browser says so as the box goes from the page, with what was chosen still on its way
  })
  assert.deepEqual([said, key.prevented, row.ofTag('input').length], [[{ id: 'fword', value: 'oak' }], 1, 0])
  row.close()
})

test('a word counts however its window is closed, once, and closing says nothing of what was chosen otherwise', async () => {
  const { said, row } = await rowOf([WORD, BUYER, WHEN], 'fbuyer=14')
  await row.press('Word: All')
  await row.does(() => row.ofTag('input')[0].given['onUpdate:modelValue']('oak'))
  const [box] = row.ofTag('input')
  await row.does(() => {
    row.ofTag('section')[0].given.onBeside()
    box.given.onChange({}) // what the browser says of a box that goes comes too late
  })
  assert.deepEqual([said, row.ofTag('input').length], [[{ id: 'fword', value: 'oak' }], 0])
  await inTurn(['Word: All', 'Buyer: Ada', 'When: As each tile says'], async (words) => {
    await row.press(words)
    await row.does(() => row.ofTag('section')[0].given.onBeside())
  })
  assert.deepEqual([said.length, row.ofTag('section').length], [1, 0], 'nothing was typed or pressed in these')
  row.close()
})

test('Enter opens the one screen that is left of those looked for, and none while there are several or nothing was typed', async () => {
  const taken = []
  const countable = [{ action: 1, name: 'Sales / Orders' }, { action: 2, name: 'Sales / Order lines' }]
  const board = reactive({ asking: { type: 'number' }, countable, items: [], dragTile: null, add() {}, addAbout: async (about) => taken.push(about.action) })
  const page = await drawn(AddTile, {}, () => giveSide(() => board))
  const enter = async (typed) => {
    await page.does(() => page.ofTag('input')[0].given['onUpdate:modelValue'](typed))
    await page.does(() => page.ofTag('input')[0].given.onKeydown({ key: 'Enter', preventDefault() {} }))
    return [...taken]
  }
  assert.deepEqual([await enter('order'), await enter('nothing like it'), await enter('lines')], [[], [], [2]])
  board.countable = countable.slice(0, 1)
  assert.deepEqual([await enter(' '), await enter('sales')], [[2], [2, 1]], 'the only one there is has to be looked for as well')
  page.close()
})

test('a window that is closed chooses nothing any more', async () => {
  const window = { name: 'WindowThatIsLate', props: ['filter', 'value'], emits: ['choose', 'close'], setup: (_props, { emit }) => () => h('i', { onClick: (...what) => emit(...what) }) }
  const { said, row } = await rowOf([WORD], '', { ...DashboardFilters, components: { FilterWindow: window } })
  await row.press('Word: All')
  const { given } = row.ofTag('i').at(-1)
  await row.does(() => {
    given.onClick('choose', 'oak')
    given.onClick('close')
    given.onClick('choose', 'elm')
  })
  assert.deepEqual(said, [{ id: 'fword', value: 'oak' }])
  row.close()
})

test('the arrows beside a time go to the one before and the one after', async () => {
  const { said, row } = await rowOf([WHEN], 'fwhen=last_month')
  await row.press('The time before')
  await row.press('The time after')
  assert.deepEqual(said.map((one) => one.value), ['2026-10-01~2026-10-31', 'month'])
  row.close()
})

test('the first day is typed in the first box and the last one in the second', async () => {
  const { said, row } = await rowOf([WHEN])
  await row.press('When: As each tile says')
  const [first, last] = row.ofTag('input')
  await row.does(() => first.given.onChange({ target: { value: '2026-02-01' } }))
  await row.does(() => last.given.onChange({ target: { value: '2026-02-03' } }))
  assert.deepEqual(said, [{ id: 'fwhen', value: '2026-02-01~2026-02-03' }])
  row.close()
})

test('the keys go to the first filter when all is taken off, and to the window when a record is', async () => {
  const { said, props, row } = await rowOf([BUYER, WHEN], 'fbuyer=14,15')
  const focused = []
  const [first] = row.ofTag('div').filter((node) => isOf(node, 'ds-filter')).map((node) => all(node).find((one) => isOf(one, 'ds-choose')))
  asInBrowser(first, focused, 'the first filter')
  asInBrowser(row.ofClass('ds-filters'), focused, 'the row')
  await row.press('Take all off')
  assert.deepEqual([focused, said], [['the first filter'], ['clear']])

  await row.press('Buyer: Ada, Bo')
  const [window] = row.ofTag('section')
  asInBrowser(window, focused, 'the window')
  asInBrowser(row.ofClass('ds-window'), focused, 'what is in it')
  await row.press('without 14')
  assert.deepEqual([focused.at(-1), said.at(-1)], ['the window', { id: 'fbuyer', value: [15] }])
  await row.does(() => Object.assign(props, { chosen: { ...props.chosen, fbuyer: [15] } }))
  assert.equal(focused.length, 2, 'only a press takes the keys there')
  row.close()
})

// ---- when a tile asks, and what it shows ----

const propsOf = (tile = {}, more = {}) => shallowReactive({ tile: { ...NUMBER, ...tile }, today: TODAY, menus: [], go: () => {}, picked: [], aside: [], narrowed: false, ...more })
const dayFrom = ({ domain }) => domain[0][2]

test('a tile asks once it is scrolled to, and not again when it is once more', async () => {
  const watched = []
  globalThis.window.IntersectionObserver = function IntersectionObserver(seen) {
    return { observe: (node) => watched.push([seen, node]), disconnect: () => watched.push('gone') }
  }
  const tile = await drawn(DashboardTile, propsOf())
  const [[seen, node]] = watched
  assert.deepEqual([asked.length, isOf(node, 'ds-tile')], [0, true])
  const comes = (...places) => tile.does(() => seen(places.map((isIntersecting) => ({ isIntersecting }))))
  await comes(false)
  assert.equal(asked.length, 0)
  await comes(false, true)
  assert.equal(asked.length, 1)
  await tile.does(() => asked[0].answer(3))
  await comes(false)
  await comes(true)
  assert.deepEqual([asked.length, tile.words()], [1, 'Sold 3'])
  tile.close()
  assert.equal(watched.at(-1), 'gone')
})

test('an answer that comes after a later one is not shown, and nobody waits for it', async () => {
  const props = propsOf({}, { picked: [monthOf()] })
  const tile = await drawn(DashboardTile, props)
  await tile.change({ picked: [monthOf('today')] })
  assert.deepEqual([asked.map(dayFrom), asked.map(({ signal }) => signal.aborted)], [['2026-12-01', '2026-12-24'], [true, false]])
  await tile.does(() => asked[1].answer(2))
  await tile.does(() => asked[0].answer(1))
  assert.equal(tile.words(), 'Sold 2 Today')
  await tile.change({ picked: [monthOf('year')] })
  await tile.change({ picked: [monthOf('week')] })
  await tile.does(() => asked[2].fail())
  assert.equal(tile.words(), 'Sold 2 Today', 'nor is it said that it could not be read')
  tile.close()
  assert.equal(asked[3].signal.aborted, true, 'a tile that is gone waits for nothing')
})

test('what waits for its turn is not asked any more once something else is chosen or the tile is gone', async () => {
  const ends = []
  const busy = Array.from({ length: 4 }, () => fewAtOnce(() => new Promise((done) => {
    ends.push(done)
  })))
  const props = propsOf({}, { picked: [monthOf()] })
  const [tile, gone] = [await drawn(DashboardTile, props), await drawn(DashboardTile, propsOf({ id: 'n2' }, { picked: [monthOf('year')] }))]
  await inTurn(['today', 'week'], (time) => tile.change({ picked: [monthOf(time)] }))
  gone.close()
  assert.equal(asked.length, 0)
  await tile.does(() => ends.forEach((done) => done()))
  await Promise.all(busy)
  assert.deepEqual(asked.map(dayFrom), ['2026-12-21'], 'only what is chosen now')
  await tile.does(() => asked[0].answer(1))
  tile.close()
})

test('a slow answer to what was chosen before does not make the next one count as slow', async () => {
  let clock = 0
  mock.method(performance, 'now', () => clock)
  const props = propsOf({}, { picked: [monthOf()] })
  const tile = await drawn(DashboardTile, props)
  await tile.change({ picked: [monthOf('today')] })
  clock = 5000
  await tile.does(() => asked[0].answer(1))
  await tile.does(() => asked[1].answer(2))
  assert.match(tile.words(), /^Sold As of \d\d:\d\d.* 2 Today$/u, 'its own question took as long')
  await tile.change({ picked: [monthOf('week')] })
  clock = 5900
  await tile.change({ picked: [monthOf('year')] })
  clock = 6100
  await tile.does(() => asked[2].answer(3)) // 1100 milliseconds after it was asked
  await tile.does(() => asked[3].answer(4)) // 200
  assert.equal(tile.words(), 'Sold 4 This year')
  tile.close()
})

test('a goal comes back with the number it was made for, and not over that of a part', async () => {
  const tile = await drawn(DashboardTile, propsOf({ goal: '10' }))
  await tile.does(() => asked[0].answer(5))
  assert.equal(tile.words(), 'Sold 5 50% of 10')
  await tile.change({ picked: [monthOf('today')], narrowed: true })
  assert.equal(tile.words(), 'Sold 5', 'a part is looked at')
  await tile.does(() => asked[1].answer(1))
  assert.equal(tile.words(), 'Sold 1 Today')
  await tile.change({ picked: [], narrowed: false })
  assert.equal(tile.words(), 'Sold 1 Today', 'the number of the part is still there')
  await tile.does(() => asked[2].answer(5))
  assert.equal(tile.words(), 'Sold 5 50% of 10')
  tile.close()
})

test('a goal stays where only what a filter begins with was changed, and the number is still right', async () => {
  const tile = await drawn(DashboardTile, propsOf({ goal: '10' }, { picked: [monthOf()], narrowed: true }))
  await tile.does(() => asked[0].answer(5))
  assert.equal(tile.words(), 'Sold 5 This month')
  await tile.change({ narrowed: false }) // its maker lets it begin with this month
  assert.deepEqual([tile.words(), asked.length], ['Sold 5 This month 50% of 10', 1])
  tile.close()
})

test('the list behind a tile is of the records it counted, also while another choice is on its way', async () => {
  state.menus = [{ id: 10, name: 'Sales', action: { model: 'ir.actions.act_window', id: 7, res_model: 'sale.order' }, children: [] }]
  const went = []
  const tile = await drawn(DashboardTile, propsOf({}, { menus: state.menus, go: (address) => went.push(new URLSearchParams(address.split('?')[1])), picked: [monthOf()] }))
  await tile.does(() => asked[0].answer(5))
  await tile.change({ picked: [monthOf('today')], today: TODAY + DAY })
  await tile.does(() => tile.ofClass('ds-number').given.onClick({}))
  const [address] = went
  assert.deepEqual([JSON.parse(address.get('d')), address.get('dn')], [asked[0].domain, 'Sold, month'])
  tile.close()
})

test('the list behind a part of a chart is of that part of the records the chart counted', async () => {
  state.menus = [{ id: 10, name: 'Sales', action: { model: 'ir.actions.act_window', id: 7, res_model: 'sale.order' }, children: [] }]
  const went = []
  const { components } = DashboardTile
  const chart = { name: 'ChartOfTest', props: { tile: Object, said: Object, canOpen: Boolean }, emits: ['open'], setup: (_props, { emit }) => () => h('i', { onClick: () => emit('open', { within: [['state', '=', 'sale']], words: 'Sold ones' }) }) }
  const tile = await drawn({ ...DashboardTile, components: { ...components, NumberTile: chart } }, propsOf({}, { menus: state.menus, go: (address) => went.push(new URLSearchParams(address.split('?')[1])), picked: [monthOf()] }))
  await tile.does(() => asked[0].answer(5))
  await tile.does(() => tile.ofTag('i')[0].given.onClick())
  assert.deepEqual([JSON.parse(went[0].get('d')), went[0].get('dn')], [[...asked[0].domain, ['state', '=', 'sale']], 'Sold ones, month'])
  tile.close()
})

test('a tile says by name what it does not follow', async () => {
  const props = propsOf({ title: '' })
  const tile = await drawn(DashboardTile, props)
  assert.equal(tile.has('ds-aside'), false)
  await inTurn([[['State'], 'Does not follow "State"'], [['State', 'Buyer'], 'Does not follow "State", "Buyer"']], async ([aside, words]) => {
    await tile.change({ aside })
    const { text, given } = tile.ofClass('ds-aside')
    assert.deepEqual([text, given.title], [words, words])
  })
  tile.close()
})

test('each tile of the grid gets what is chosen of what it follows, and the name of what it does not', async () => {
  const got = {}
  const tile = { name: 'TileOfTest', props: ['tile', 'today', 'menus', 'go', 'isLost', 'picked', 'aside', 'narrowed'], setup: (props) => () => void (got[props.tile.id] = [props.picked.map((one) => one.value), props.aside, props.narrowed]) }
  const items = [{ ...NUMBER, follows: [{ filter: 'fwhen', field: 'day' }] }, { ...NUMBER, id: 'n2', col: 4 }]
  const filters = [WHEN, WORD]
  const grid = await drawn({ ...DashboardGrid, components: { DashboardTile: tile } }, { items, today: TODAY, filters, chosen: chosenFrom('fwhen=today', filters) })
  assert.deepEqual(got, { n1: [['today'], [], true], n2: [[], ['When'], false] })
  grid.close()
})

// ---- numbers worked out of others ----

const [SOLD, ORDERS, EACH] = [
  { ...NUMBER, rules: [['state', '=', 'sale']] },
  { ...NUMBER, id: 'n2', title: 'Orders', col: 4 },
  { id: 's1', type: 'sum', title: 'Each', first: 'n1', how: 'divided', second: 'n2', col: 7, row: 1, span: 3, rows: 3 },
]
const OTHER = { ...NUMBER, id: 'n3', title: 'Other', col: 10 }
// The grid with these tiles. `says(id)`: what a tile says; `sees(...ids)`: scrolls to these and no others.
async function numbersOf(items, more = {}) {
  const watched = []
  globalThis.window.IntersectionObserver = function IntersectionObserver(seen) {
    return { observe: (node) => watched.push([seen, node]), disconnect() {} }
  }
  const props = shallowReactive({ items, today: TODAY, menus: [], go: () => {}, ...more })
  const grid = await drawn(DashboardGrid, props)
  const tileOf = (id) => grid.ofTag('section').find((node) => node.given['data-tile'] === id)
  return {
    grid,
    tileOf,
    says: (id) => wordsOf(tileOf(id)),
    sees: (...ids) => grid.does(() => watched.forEach(([seen, node]) => seen([{ isIntersecting: ids.includes(node.given['data-tile']) }]))),
    change: (changed) => grid.does(() => Object.assign(props, changed)),
    press: (id) => grid.does(() => all(tileOf(id)).find((node) => node.tag === 'button').given.onClick({})),
    answers: (...numbers) => grid.does(() => numbers.forEach((number, at) => asked[at].answer(number))),
  }
}

test('what a sum is made of asks also out of sight, and the sum shows nothing until all of it is there', async () => {
  const { grid, tileOf, says, sees } = await numbersOf([SOLD, ORDERS, OTHER, EACH])
  assert.equal(asked.length, 0)
  await sees('s1')
  assert.deepEqual(asked.map((one) => one.domain), [[['state', '=', 'sale']], []], 'its two numbers and no other')
  await grid.does(() => asked[0].answer(6))
  assert.deepEqual([says('s1'), isOf(tileOf('s1'), 'asked')], ['Each', true], 'half of it is not shown')
  await grid.does(() => asked[1].answer(4))
  assert.deepEqual([says('s1'), says('n1'), asked.length], ['Each 1.5', 'Sold 6', 2])
  assert.deepEqual([all(tileOf('s1')).filter((node) => node.tag === 'button').length, isOf(tileOf('s1'), 'number')], [0, true], 'it opens nothing')
  await sees('n1', 'n2', 's1')
  assert.equal(asked.length, 2, 'what is there is not asked again')
  grid.close()
})

test('a reader sees each sum of a dashboard, though only what sums are made of has an id there', async () => {
  const [other, each] = [OTHER, EACH].map((tile) => ({ ...tile, id: undefined }))
  const sold = { ...SOLD, follows: [{ filter: 'fwhen', field: 'day' }] }
  const { grid, sees, answers } = await numbersOf([other, sold, ORDERS, { ...each, row: 4 }, { ...each, title: 'Less', how: 'minus', row: 7 }], { filters: [WHEN], chosen: chosenFrom('fwhen=today', [WHEN]) })
  await sees(grid.ofTag('section').find((node) => wordsOf(node).startsWith('Less')).given['data-tile'])
  assert.equal(asked.length, 2, 'what it is made of, and not the first one without an id')
  await answers(6, 4)
  const partly = 'A part of it does not follow "When"'
  assert.deepEqual(grid.ofTag('section').map(wordsOf).filter((words) => !/^(?:Other|Orders|Sold)/u.test(words)), [`Each ${partly} 1.5`, `Less ${partly} 2`])
  grid.close()
})

test('a sum of a sum asks for all of it, and for what it is made of from now on', async () => {
  const twice = { id: 's2', type: 'sum', title: 'Twice', first: 's1', how: 'times', number: '2', col: 1, row: 4, span: 3, rows: 3 }
  const { grid, says, sees, change, answers } = await numbersOf([SOLD, ORDERS, OTHER, EACH, twice])
  await sees('s2')
  await answers(6, 4)
  assert.deepEqual([says('s2'), says('s1')], ['Twice 3', 'Each 1.5'])
  await change({ items: [SOLD, ORDERS, OTHER, EACH, { ...twice, first: 'n3' }] })
  assert.deepEqual([asked.length, says('s2')], [3, 'Twice 3'], 'what it came to stays until the other is there')
  await grid.does(() => asked[2].answer(7))
  assert.equal(says('s2'), 'Twice 14')
  grid.close()
})

test('a sum asks for what another sum it is made of is made of now, though that is not looked at', async () => {
  const twice = { id: 's2', type: 'sum', title: 'Twice', first: 's1', how: 'times', number: '2', col: 1, row: 4, span: 3, rows: 3 }
  const { grid, says, sees, change, answers } = await numbersOf([SOLD, ORDERS, OTHER, EACH, twice])
  await sees('s2')
  await answers(6, 4)
  await change({ items: [SOLD, ORDERS, OTHER, { ...EACH, second: 'n3' }, twice] })
  assert.equal(asked.length, 3)
  await grid.does(() => asked[2].answer(3))
  assert.equal(says('s2'), 'Twice 4')
  grid.close()
})

test('a number that was read before a sum needs it is read again, unless it is still in sight', async () => {
  const { grid, says, sees, answers } = await numbersOf([SOLD, ORDERS, OTHER, EACH])
  await sees('n1')
  await answers(6)
  await sees() // nobody follows it from now on
  await sees('s1')
  assert.equal(asked.length, 3)
  const [again, other] = [asked.find((one, at) => at && one.domain.length), asked.find((one) => !one.domain.length)]
  await grid.does(() => other.answer(4))
  assert.equal(says('s1'), 'Each', 'what was read long ago is not divided by what was read now')
  await grid.does(() => again.answer(8))
  assert.equal(says('s1'), 'Each 2')
  grid.close()
  asked.splice(0)
  const still = await numbersOf([SOLD, ORDERS, EACH])
  await still.sees('n1')
  await still.answers(6)
  await still.sees('n1', 's1')
  assert.deepEqual(asked.map((one) => one.domain.length), [1, 0])
  still.grid.close()
})

test('a sum of which a part failed says so, and trying again asks that part alone', async () => {
  const { grid, says, sees, press } = await numbersOf([SOLD, ORDERS, EACH])
  await sees('s1')
  await grid.does(() => asked[0].answer(6))
  await grid.does(() => asked[1].fail())
  assert.deepEqual([says('s1'), says('n1'), says('n2')], ['Each Could not be read. Try again', 'Sold 6', 'Orders Could not be read. Try again'])
  await press('s1')
  assert.deepEqual([asked.length, asked[2].domain, says('s1')], [3, [], 'Each'])
  await grid.does(() => asked[2].answer(4))
  assert.deepEqual([says('s1'), says('n2')], ['Each 1.5', 'Orders 4'])
  grid.close()
})

test('a sum without a title says what it is made of, is held against its goal, and says where it cannot be worked out', async () => {
  const right = await numbersOf([SOLD, ORDERS, { ...EACH, title: '', goal: '2' }])
  await right.sees('s1')
  await right.answers(6, 4)
  assert.equal(right.says('s1'), '1.5 Sold ÷ Orders 75% of 2')
  right.grid.close()
  asked.splice(0)
  const wrong = await numbersOf([SOLD, ORDERS, { ...EACH, goal: '2' }])
  await wrong.sees('s1')
  await wrong.answers(6, 0)
  assert.equal(wrong.says('s1'), 'Each – It cannot be worked out right now.')
  assert.equal(wordsOf(wrong.grid.ofClass('ds-why')), 'It cannot be worked out right now.', 'not in the line that a low tile leaves out')
  wrong.grid.close()
})

test('a sum waits for what a reader chose, and says which of it only a part of it follows', async () => {
  const follows = [{ filter: 'fwhen', field: 'day' }]
  const filters = [WHEN]
  const { grid, says, sees, change, answers } = await numbersOf([{ ...SOLD, follows }, { ...ORDERS, follows }, OTHER, { ...EACH, goal: '2' }, { ...EACH, id: 's2', title: 'Mixed', second: 'n3', row: 4 }], { filters, chosen: chosenFrom('', filters) })
  await sees('s1', 's2')
  await answers(6, 4, 3)
  assert.deepEqual([says('s1'), says('s2')], ['Each 1.5 75% of 2', 'Mixed 2'])
  await change({ chosen: chosenFrom('fwhen=today', filters) })
  assert.equal(asked.length, 5, 'only what follows it asks again')
  await grid.does(() => asked[3].answer(1))
  assert.equal(says('s1'), 'Each 1.5 75% of 2', 'nothing is worked out of a new number and an old one')
  await grid.does(() => asked[4].answer(2))
  assert.deepEqual([says('s1'), says('s2')], ['Each 0.5', 'Mixed A part of it does not follow "When" 0.33'], 'its goal was made for all of it')
  grid.close()
})

test('a number to be worked out is offered once there is one to work with', async () => {
  const board = reactive({ asking: null, countable: [], dragTile: null, items: [{ id: 'w', type: 'words' }], add() {} })
  const page = await drawn(AddTile, {}, () => giveSide(() => board))
  const offered = () => {
    const found = page.ofTag('button').find((node) => wordsOf(node).startsWith('Worked out'))
    return [wordsOf(found), Boolean(found.given.disabled)]
  }
  assert.deepEqual(offered(), ['Worked out Put a number on the dashboard first.', true])
  await page.does(() => Object.assign(board, { items: [NUMBER] }))
  assert.deepEqual(offered(), ['Worked out Out of other numbers on this dashboard', false])
  page.close()
})

// ---- a table ----

const TALLY = { ...NUMBER, id: 'tt', type: 'table', title: 'By buyer', by: 'buyer_id', values: ['__count'] }
const isBuyer = (id) => [['buyer_id', '=', id]]
const isState = (value) => [['state', '=', value]]
// What a table was told (readTable in table.js): two buyers in two states, or what else is said of it.
const toldOf = (more = {}) => ({
  by: { label: 'Buyer', text: 'buyer_id' },
  across: { label: 'State', text: 'state' },
  measures: [{ name: '__count', label: 'How many', field: null }],
  values: [{ measure: '' }],
  lines: [{ key: '1', label: 'Ada', within: isBuyer(1), cells: [[3], [null]], all: [3] }, { key: '2', label: 'Bo', within: isBuyer(2), cells: [[0], [1200]], all: [1200] }],
  columns: [{ key: 'a', label: 'Open', within: isState('draft'), all: [3] }, { key: 'b', label: 'Sold', within: isState('sale'), all: [1200] }],
  all: [1203],
  cut: { lines: '', columns: '' },
  ...more,
})
async function tableOf(said = {}, more = {}) {
  const went = []
  const table = await drawn(TableTile, shallowReactive({ tile: TALLY, said: toldOf(said), menus: [], canOpen: true, onOpen: (what) => went.push(what), ...more }))
  const rows = () => table.ofTag('tr').map((row) => row.children.filter((cell) => ['th', 'td'].includes(cell.tag)))
  return { ...table, went, rows, written: () => rows().map((row) => row.map(wordsOf).join(' | ')) }
}
const menuOf = (id) => [{ id: 10, name: 'Sales', action: { model: 'ir.actions.act_window', id, res_model: 'sale.order' }, children: [] }]

test('a table is one for those who hear it as well: a caption, and heads that say what they are for', async () => {
  const table = await tableOf()
  assert.deepEqual(table.written(), ['Buyer | Open | Sold | All', 'Ada | 3 | – | 3', 'Bo | 0 | 1,200 | 1,200', 'All | 3 | 1,200 | 1,203'])
  assert.equal(wordsOf(table.ofTag('caption')[0]), 'How many for each Buyer and each State')
  const scopes = table.rows().map((row) => row.map((cell) => cell.given.scope || '').join())
  assert.deepEqual(scopes, ['col,col,col,col', 'row,,,', 'row,,,', 'row,,,'])
  assert.deepEqual([table.has('ds-cut'), table.has('ds-more')], [false, false])
  table.close()
})

test('a press on a cell, on what a line or a column is called and on a total opens the records behind it', async () => {
  const table = await tableOf()
  const buttons = table.rows().map((row) => row.map((cell) => all(cell).find((node) => node.tag === 'button')))
  assert.deepEqual(buttons.map((row) => row.map((button) => (button ? 'x' : '-')).join('')), ['-xx-', 'xx-x', 'xxxx', '-xxx'], 'nothing is behind a cell without records')
  await table.does(() => [buttons[2][2], buttons[1][0], buttons[0][1], buttons[1][3], buttons[3][2], buttons[3][3]].forEach((button) => button.given.onClick({})))
  assert.deepEqual(table.went.map(({ within, words }) => [within, words]), [
    [[...isBuyer(2), ...isState('sale')], 'Bo / Sold'],
    [isBuyer(1), 'Ada'],
    [isState('draft'), 'Open'],
    [isBuyer(1), 'Ada'],
    [isState('sale'), 'Sold'],
    [[], ''],
  ])
  table.close()
  const still = await tableOf({}, { canOpen: false })
  assert.deepEqual([still.ofTag('button').length, still.written()[2]], [0, 'Bo | 0 | 1,200 | 1,200'])
  still.close()
})

test('two numbers split each column under a second head, one column stands alone, and one line needs no line of all', async () => {
  const measures = [{ name: '__count', label: 'How many', field: null }, { name: 'pieces', label: 'Pieces', field: fieldOf('pieces', 'integer') }]
  const [line] = toldOf().lines
  const both = { measures, values: [{ measure: '', how: 'avg' }, { measure: 'pieces', how: 'avg' }], lines: [{ ...line, cells: [[3, 1.5], [null, null]], all: [3, 1.5] }], all: [3, 1.5] }
  const table = await tableOf(both, { tile: { ...TALLY, how: 'avg' } })
  assert.deepEqual(table.written(), ['Buyer | Open | Sold | All', 'How many | Pieces | How many | Pieces | How many | Pieces', 'Ada | 3 | 1.5 | – | – | 3 | 1.5'])
  const [head] = table.rows()
  assert.deepEqual(head.map(({ given }) => [given.scope, given.rowspan, given.colspan].map(String).join()), ['col,2,undefined', 'colgroup,undefined,2', 'colgroup,undefined,2', 'colgroup,undefined,2'])
  assert.deepEqual(table.ofTag('colgroup').map(({ given }) => given?.span || 1), [1, 2, 2, 2], 'a head of several columns is one for them only where they are a group')
  table.close()
  const alone = await tableOf({ across: null, columns: [], lines: toldOf().lines.map((one) => ({ ...one, cells: [] })) })
  assert.deepEqual([alone.written(), wordsOf(alone.ofTag('caption')[0])], [['Buyer | How many', 'Ada | 3', 'Bo | 1,200', 'All | 1,203'], 'How many for each Buyer'])
  alone.close()
  const none = await tableOf({ lines: [], columns: [] })
  assert.equal(none.words(), 'Nothing here right now')
  none.close()
})

test('a table says what it does not show', async () => {
  const notes = async (lines, columns) => {
    const table = await tableOf({ cut: { lines, columns } })
    const said = table.ofTag('small').map(wordsOf)
    table.close()
    return said
  }
  assert.deepEqual(await notes('groups', 'groups'), ['Only the 20 largest are shown. The totals count all of them.', 'Only the 8 largest columns are shown. The totals count all of them.'])
  assert.deepEqual(await notes('dates', 'dates'), ['Only the latest 20 are shown.', 'Only the latest 8 columns are shown.'])
  assert.equal((await notes('', 'dates')).length, 1)
})

test('the whole table is offered where the menu has one that says the same, and opens as this one stands', async () => {
  const modes = { 401: ['list', 'pivot'], 402: ['list'] }
  api.action = async (id) => ({ id, view_mode: modes[id] })
  const isOffered = async (menus, said = {}, more = {}) => {
    const table = await tableOf(said, { menus, ...more })
    const has = table.has('ds-more')
    table.close()
    return has
  }
  const average = { values: [{ measure: '' }, { measure: 'pieces', how: 'avg' }] }
  assert.deepEqual([await isOffered(menuOf(401)), await isOffered(menuOf(402)), await isOffered(menuOf(401), average), await isOffered(menuOf(401), {}, { canOpen: false }), await isOffered([])], [true, false, false, false, false], 'the one of the menu adds up')
  const went = []
  const answers = [[['sale', 4]], [['sale', 4]], [[4]]]
  api.model = async (model, action) => (action === 'fields_get' ? { fields: FIELDS } : { groups: answers.shift() })
  const tile = await drawn(DashboardTile, propsOf({ ...TALLY, by: 'state', rules: isBuyer(14) }, { menus: menuOf(401), go: (address) => went.push(new URLSearchParams(address.split('?')[1])) }))
  await tile.press('Open the whole table')
  await tile.press('Sold')
  const [whole, line] = went.map((address) => ['v', 'r', 'f', 'd', 'dn'].map((key) => address.get(key)))
  assert.deepEqual([whole, line], [['pivot', '__count,state,', '-', '[["buyer_id","=",14]]', 'By buyer'], [null, null, '-', '[["buyer_id","=",14],["state","=","sale"]]', 'Sold']])
  tile.close()
})

// ---- the page and the canvas ----

const NO_GRID = { name: 'GridOfTest', props: ['items', 'today', 'filters', 'chosen', 'menus', 'go', 'lost'], setup: (props) => () => h('p', { class: 'grid' }, `${props.today} ${props.filters.map((one) => one.name)}`) }

test('the page asks where the server answers, and the address of its program is one that is built', async () => {
  const sent = []
  globalThis.fetch = async (address, { body }) => {
    sent.push([address, JSON.parse(body)])
    return new globalThis.Response(JSON.stringify({ name: 'Sales', items: [], filters: [] }), { status: 200, headers: { 'Content-Type': 'application/json' } })
  }
  const page = await drawn(DashboardPage, { dashboard: 3 })
  assert.deepEqual(sent, [['/api/studio/dashboard', { dashboard: 3 }]])
  assert.match(page.words(), /^Sales There is nothing here/u)
  page.close()
  // "/studio/dashboard.js" is what the entry of the menu says (StudioDashboardTests.cpp).
  const build = readFileSync(new URL('../../apps/studio/editor/vite.config.mjs', import.meta.url), 'utf8')
  assert.match(build, /base: '\/studio\/'/u)
  assert.match(build, /dashboard: resolve\(import\.meta\.dirname, 'src\/dashboards\/dashboard\.js'\)/u)
  assert.match(build, /\[[^\]]*'dashboard'[^\]]*\]\.includes\(chunk\.name\) \? '\[name\]\.js'/u)
})

test('what is chosen right after something else does not take it back', async () => {
  globalThis.fetch = async () => new globalThis.Response(JSON.stringify({ name: 'Sales', items: [{ ...NUMBER, follows: [{ filter: 'fwhen', field: 'day' }, { filter: 'fword', field: 'note' }] }], filters: [{ id: 'fwhen', kind: 'date' }, { id: 'fword', kind: 'text' }] }), { status: 200, headers: { 'Content-Type': 'application/json' } })
  const row = { name: 'RowOfTest', props: ['filters', 'chosen', 'items', 'today'], emits: ['choose', 'clear'], setup: (_props, { emit }) => () => h('i', { onClick: (what) => emit('choose', what) }) }
  const page = await drawn({ ...DashboardPage, components: { DashboardFilters: row, DashboardGrid: NO_GRID } }, { dashboard: 3 })
  const [{ given }] = page.ofTag('i')
  given.onClick({ id: 'fword', value: 'oak' })
  given.onClick({ id: 'fwhen', value: 'month' }) // before the browser has said that the address is another
  assert.equal(globalThis.location.hash, '#/s/studio.dashboard.3?fwhen=month&fword=oak')
  page.close()
})

// The canvas for a board with these tiles.
async function canvasOf(items, filters = []) {
  globalThis.ResizeObserver = function ResizeObserver() {
    return { observe() {}, disconnect() {} }
  }
  const board = reactive({ title: 'Sales', items, filters, looking: true, lost: [], picked: '', tile: null, tab: '', add() {}, pick() {} })
  return drawn({ ...DashboardCanvas, components: { ...DashboardCanvas.components, DashboardGrid: NO_GRID } }, {}, () => giveSide(() => board))
}

test('the page and the canvas both know when it is another day, for as long as they are there', async () => {
  globalThis.fetch = async () => new globalThis.Response(JSON.stringify({ name: 'Sales', items: [NUMBER], filters: [] }), { status: 200, headers: { 'Content-Type': 'application/json' } })
  mock.timers.enable({ apis: ['Date', 'setInterval'], now: TODAY + DAY - 1000 })
  const both = [await canvasOf([NUMBER]), await drawn({ ...DashboardPage, components: { ...DashboardPage.components, DashboardGrid: NO_GRID } }, { dashboard: 3 })]
  const days = () => both.map((one) => Number(wordsOf(one.ofClass('grid')).split(' ')[0]))
  assert.deepEqual(days(), [TODAY, TODAY])
  mock.timers.tick(30000)
  await passTurns(20)
  assert.deepEqual(days(), [TODAY + DAY, TODAY + DAY])
  const stopped = mock.method(globalThis, 'clearInterval')
  both.forEach((one) => one.close())
  assert.equal(stopped.mock.callCount(), 2)
})

test('the tiles of the canvas are drawn once it is known what they follow', async () => {
  let tell = null
  const { model } = api
  api.model = async (...what) => {
    if (what[1] === 'fields_get') {
      await new Promise((done) => {
        tell = done
      })
    }
    return model(...what)
  }
  const canvas = await canvasOf([{ ...NUMBER, follows: [{ filter: 'fwhen', field: 'day' }] }], [{ id: 'fwhen', kind: 'date', start: 'month' }])
  assert.equal(canvas.has('grid'), false)
  await canvas.does(tell)
  assert.equal(wordsOf(canvas.ofClass('grid')).split(' ')[1], 'Day')
  canvas.close()
})
