// Tests the side of Studio for dashboards (apps/studio/editor/src/dashboards): what a new tile shows and where it goes, what moves up
// when one is taken off, what a draft is said to change, and that no number is cut. More of it is in studio-editor.test.mjs. The
// server is pretended. Run by itself: node --import ./client/tests/client-loader.mjs --test tests/apps/dashboards-editor.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, mock, test } from 'node:test'

import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { settlePromises } from '../../client/tests/waiting.js'

globalThis.localStorage = { getItem: () => null, setItem() {} } // the client reads its language as it starts
const { api, session } = await import('@client/server/api.js')
const { forgetFields } = await import('@client/shared/exchange.js')
const { inTurn } = await import('@client/shared/in-turn.js')
const { answer, state } = await import('@client/shared/store.js')
const { fitting, newId, newTile, rulesOf, tellingFields } = await import('../../apps/studio/editor/src/dashboards/choices.js')
const { canFollow, furtherFields, hasTimeBefore, offeredFor, proposedField } = await import('../../apps/studio/editor/src/dashboards/filters.js')
const { firstRoom, withoutTile } = await import('../../apps/studio/editor/src/dashboards/places.js')
const { side } = await import('../../apps/studio/editor/src/dashboards/side.js')
const { sentences } = await import('../../apps/studio/editor/src/dashboards/words.js')

const fieldOf = (name, type, more = {}) => ({ name, type, label: name, sortable: true, searchable: true, ...more })
const FIELDS = [
  fieldOf('name', 'char'),
  fieldOf('company_id', 'many2one', { model: 'res.company' }),
  fieldOf('buyer_id', 'many2one', { model: 'res.partner' }),
  fieldOf('carrier_id', 'many2one', { model: 'delivery.carrier' }),
  fieldOf('arrival', 'selection', { selection: [] }),
  fieldOf('state', 'selection', { selection: [] }),
  fieldOf('day', 'date'),
]
const ORDERS = { model: 'sale.order', label: 'Orders' }
// How many values each field has in the records there are, for the pretended server.
let values = {}
let asked = []
const groupsOf = ({ groupby: [by], limit }) => {
  asked.push(by)
  if (!(by in values)) {
    throw new Error('it cannot be asked')
  }
  return { groups: Array.from({ length: Math.min(values[by], limit) }, (_, at) => [at, 1]) }
}

const tileAt = (id, col, row, span = 4, rows = 2) => ({ id, type: 'words', text: id, col, row, span, rows })
const places = (items) => items.map(({ id, col, row }) => `${id} ${col}/${row}`).join(', ')

beforeEach(() => {
  mock.timers.reset()
  mock.timers.enable({ apis: ['setTimeout', 'Date'] })
  state.menus = []
  state.message = null
  session.user = { uid: 2, name: 'Anna', multi_company: true, companies: [{ id: 1 }, { id: 2 }] } // so that the company is offered
  values = {}
  asked = []
  forgetFields()
})
async function opened(items = []) {
  const content = { name: 'Sales', place: '', roles: [], items }
  const answers = { own_dashboards: '[]', places_for_dashboards: '[]', roles: '[]', lost_in_dashboard: '[]', keep_draft: 'mark', work_on: JSON.stringify({ published: 0, content, draft: null, history: [] }) }
  api.call = async (model, ids, method) => answers[method]
  api.model = async (model, action, body) => (action === 'fields_get' ? { fields: FIELDS } : groupsOf(body))
  const board = side()
  await board.open('4')
  return board
}

// ---- what a new tile shows ----

test('a new chart is about a field with more than one value, and never about the company', async () => {
  const fits = fitting(FIELDS)
  assert.ok(fits.groups.some(([name]) => name === 'company_id'), 'a person can still choose it')
  const chosen = async (type, known) => {
    values = known
    asked = []
    return newTile(type, ORDERS, fits, await tellingFields(type, fits, async (body) => groupsOf(body)))
  }
  assert.equal((await chosen('chart', { arrival: 1, state: 2, buyer_id: 5 })).by, 'state')
  assert.deepEqual(asked, ['arrival', 'state'], 'no more is asked than has to be')
  assert.equal((await chosen('chart', { arrival: 1, state: 1, buyer_id: 2 })).by, 'buyer_id')
  const byDay = await chosen('chart', { arrival: 0, state: 1, buyer_id: 1, carrier_id: 1, 'day:month': 3 })
  assert.deepEqual([byDay.by, byDay.part], ['day', 'month'])
  assert.equal((await chosen('chart', {})).by, 'arrival', 'where nothing is known the first will do')
  assert.ok(!asked.includes('company_id'))
  assert.deepEqual((await chosen('records', { arrival: 1, state: 2, buyer_id: 1, carrier_id: 2 })).fields, ['name', 'carrier_id', 'state'])
  assert.deepEqual((await chosen('records', {})).fields, ['name', 'buyer_id', 'arrival'])
  const [people, choices] = [{ buyer_id: 1, carrier_id: 1 }, { arrival: 1, state: 1 }]
  assert.deepEqual((await chosen('records', { ...choices, buyer_id: 2 })).fields, ['name', 'buyer_id'], 'no column says the same on every line')
  assert.deepEqual((await chosen('records', { ...choices, ...people })).fields, ['name'])
  assert.equal((await chosen('chart', { ...choices, ...people, 'day:month': 1 })).by, 'arrival', 'a chart needs one all the same')
  assert.deepEqual((await chosen('records', { arrival: 0, state: 0, buyer_id: 0, carrier_id: 0 })).fields, ['name', 'buyer_id', 'arrival'], 'with no records yet nothing is known')
  await chosen('number', {})
  assert.deepEqual(asked, [], 'a number has nothing to choose')
})

test('the side asks what a new tile should be about, with the rights of whoever works on it', async () => {
  const board = await opened()
  values = { arrival: 1, state: 3 }
  await board.add('chart')
  await board.addAbout(ORDERS)
  assert.deepEqual([board.tile.by, asked], ['state', ['arrival', 'state']])
})

test('a tile about a screen counts what that screen lists', async () => {
  const board = await opened()
  const isSold = [['state', '=', 'sale']]
  const actions = { 71: { domain: isSold, domain_text: "[('state','=','sale')]" }, 72: { domain: null, domain_text: "[('buyer_id','=',uid)]" }, 73: { domain: [], domain_text: '[]' } }
  const domains = []
  api.action = async (id) => actions[id]
  api.model = async (model, action, body) => (action === 'fields_get' ? { fields: FIELDS } : (domains.push(body.domain), { groups: [[1, 1], [2, 1]] }))
  const rulesFor = async (action) => {
    state.message = null
    await board.add('chart')
    await board.addAbout({ ...ORDERS, action })
    return [board.tile.rules && [...board.tile.rules], state.message?.kind]
  }
  assert.deepEqual([await rulesFor(71), await rulesFor(72), await rulesFor(73)], [[isSold, undefined], [undefined, 'warning'], [undefined, undefined]])
  assert.deepEqual(domains, [isSold, [], []], 'what a tile shows by itself is chosen among the same records')
})

test('the rules of a screen are taken over only where the server would take them for a tile', () => {
  const within = [['line_ids', 'any', [['done', '=', false]]]]
  const taken = [[['a', '=', 1]], ['|', ['a', 'in', [1, 2]], '!', ['b', 'ilike', 'x']], within, Array.from({ length: 50 }, () => ['a', '=', 1])]
  assert.deepEqual(taken.map((domain) => rulesOf({ domain, domain_text: 'x' }) === domain), taken.map(() => true))
  const left = [[...taken[3], ['a', '=', 1]], [['a', '=', null]], [['a', 'child_of', 1]], [['a', 'in', 1]], [['a', '=', [1]]], [['a', 'in', [[1]]]], [['line_ids', 'any', []]], [['a', '=']], ['x'], null]
  assert.deepEqual(left.map((domain) => rulesOf({ domain, domain_text: 'x' })), left.map(() => null))
  assert.deepEqual([rulesOf({ domain: [], domain_text: '[]' }), rulesOf({})], [[], []], 'all are listed')
})

// ---- where tiles go ----

test('a new tile takes the first place that is large enough', async () => {
  assert.deepEqual(firstRoom([], tileAt('n', 1, 1)), { col: 1, row: 1 })
  assert.deepEqual(firstRoom([tileAt('a', 1, 1)], tileAt('n', 1, 1)), { col: 5, row: 1 })
  assert.deepEqual(firstRoom([tileAt('a', 1, 1), tileAt('b', 8, 1, 5)], tileAt('n', 1, 1)), { col: 1, row: 3 }, 'three columns are not wide enough')
  assert.deepEqual(firstRoom([tileAt('a', 1, 1, 12, 1), tileAt('b', 1, 3, 12, 1)], tileAt('n', 1, 1)), { col: 1, row: 4 }, 'nor is one row high enough')
  assert.equal(firstRoom([tileAt('a', 1, 1, 12, 59)], tileAt('n', 1, 1)), null)
  assert.deepEqual(firstRoom([tileAt('a', 1, 1, 12, 58)], tileAt('n', 1, 1)), { col: 1, row: 59 })
  const board = await opened([tileAt('a', 1, 1)])
  await board.add('words')
  await board.add('words')
  await board.add('words')
  assert.deepEqual(board.items.slice(1).map(({ col, row }) => [col, row]), [[5, 1], [9, 1], [1, 3]])
})

test('what stood under a tile that is taken off moves up into the hole, and nothing else does', () => {
  const without = (items, id) => places(withoutTile(items, items.find((one) => one.id === id)))
  const columns = [tileAt('a', 1, 1), tileAt('b', 5, 1), tileAt('c', 1, 3), tileAt('d', 5, 3), tileAt('e', 1, 5)]
  assert.equal(without(columns, 'a'), 'b 5/1, c 1/1, d 5/3, e 1/3')
  assert.equal(without(columns, 'e'), 'a 1/1, b 5/1, c 1/3, d 5/3')
  assert.equal(without([tileAt('a', 1, 1), tileAt('b', 5, 1), tileAt('wide', 1, 3, 12)], 'a'), 'b 5/1, wide 1/3', 'something is in the way')
  assert.equal(without([tileAt('a', 1, 1), tileAt('b', 5, 1, 4, 1), tileAt('wide', 1, 3, 12), tileAt('last', 9, 5)], 'a'), 'b 5/1, wide 1/2, last 9/4', 'as far as it goes')
  assert.equal(without([tileAt('a', 1, 1), tileAt('c', 1, 6)], 'a'), 'c 1/4', 'a gap somebody left stays')
})

test('taking a tile off and closing the hole are one step, which can be taken back', async () => {
  const items = [tileAt('a', 1, 1), tileAt('b', 1, 3)]
  const board = await opened(items)
  board.pick('a')
  board.takeOff()
  assert.deepEqual([places(board.items), board.draft.done.length, state.message.text], ['b 1/1', 1, 'Taken off. What stood under it moved up.'])
  await answer('undo')
  assert.equal(places(board.items), places(items))
  board.pick('a')
  board.takeOff()
  const { undo } = state.message
  board.sayAbout({ name: 'Sold' })
  undo()
  assert.deepEqual([board.draft.content.name, places(board.items)], ['Sold', 'b 1/1'], 'it takes back nothing that was done since')
  state.message = null
  board.pick('b')
  board.takeOff()
  assert.deepEqual([board.items.length, state.message], [0, null], 'where nothing moved nothing is said')
})

// ---- what a number is held against ----

const numberAt = (more = {}) => ({ id: 'n1', type: 'number', title: 'Sold', model: 'sale.order', col: 1, row: 1, span: 3, rows: 3, ...more })
const contentOf = (board) => JSON.parse(JSON.stringify(board.draft.content))

test('a number grows with its lines, in the same step of undo, and never shrinks what somebody made higher', async () => {
  const board = await opened([numberAt({ date: 'day', period: 'month' }), tileAt('under', 1, 4)])
  board.pick('n1')
  board.say({ against: 'before' })
  assert.deepEqual([board.tile.rows, places(board.items), board.draft.done.length], [4, 'n1 1/1, under 1/5', 1])
  board.say({ goal: '50' }, 'goal')
  board.say({ goal: '500' }, 'goal')
  assert.deepEqual([board.tile.rows, board.tile.goal], [5, '500'])
  board.say({ goal: '', against: '' })
  assert.equal(board.tile.rows, 5, 'nothing is made lower by itself')
  board.say({ goal: '7' })
  assert.equal(board.tile.rows, 5, 'it was high enough')
  const full = await opened([numberAt({ row: 1 }), tileAt('under', 1, 4, 12, 27), tileAt('last', 1, 31, 12, 30)])
  full.pick('n1')
  full.say({ goal: '5' })
  assert.deepEqual([full.tile.goal, full.tile.rows, places(full.items)], ['5', 3, 'n1 1/1, under 1/4, last 1/31'], 'where there is no room it stays as it is')
})

test('without a time that has one before it a number is not compared any more', async () => {
  const board = await opened([numberAt({ date: 'day', period: 'month', against: 'year' })])
  board.pick('n1')
  board.say({ period: 'late' })
  assert.equal('against' in board.tile, false)
  const filters = [{ id: 'fwhen', kind: 'date' }, { id: 'fword', kind: 'text' }]
  const lines = (...ids) => ({ follows: ids.map((filter) => ({ filter, field: 'x' })) })
  assert.deepEqual([{}, { period: 'late' }, { period: 'month' }, lines('fword'), lines('fword', 'fwhen')].map((tile) => hasTimeBefore(tile, filters)), [false, false, true, false, true])
})

// The panel of the tile that is picked on a board, with its real script.
async function panelOf(board) {
  globalThis.side = board
  const own = moduleOf('export const useSide = () => globalThis.side')
  const { setup } = await loadComponent(new URL('../../apps/studio/editor/src/dashboards/EditTile.vue', import.meta.url), { '../kit/own-side.js': own })
  return setup({}, { emit() {} })
}

test('a goal is taken as its maker types it, and only where it is one', async () => {
  const board = await opened([numberAt()])
  board.pick('n1')
  const panel = await panelOf(board)
  const typed = (text) => {
    panel.typeGoal(text)
    return [board.tile.goal, panel.goal.value, panel.isNoGoal.value]
  }
  const { usualWays, setFormats } = await import('@client/server/moments.js')
  const { decimal } = usualWays()
  assert.equal(decimal, '.')
  assert.deepEqual([typed('50,000'), typed('4.5'), typed('4.55'), typed('999999999999.99')], [['50000', '50,000', false], ['4.5', '4.5', false], ['4.55', '4.55', false], ['999999999999.99', '999999999999.99', false]])
  for (const wrong of ['4.555', '0', '-5', 'x', '1000000000000', '0.001']) {
    assert.deepEqual(typed(wrong), ['999999999999.99', wrong, true], 'what stood there stays, and what is typed as well')
  }
  panel.endGoal()
  assert.equal(panel.goal.value, '0.001', 'it is not taken away from under the fingers')
  typed('50,000')
  panel.endGoal()
  assert.equal(panel.goal.value, '50000')
  board.say({ less: true })
  assert.deepEqual([typed('')[0], 'less' in board.tile], [undefined, false], 'without a goal nothing is better')
  try {
    setFormats({ number_format: 'dot_comma' })
    assert.deepEqual([typed('1.000,5')[0]], ['1000.5'])
    panel.endGoal()
    assert.equal(panel.goal.value, '1000,5')
  } finally {
    setFormats({})
  }
})

test('what is wrong with the goal of one tile is not said of the next one', async () => {
  const board = await opened([numberAt(), numberAt({ id: 'n2', col: 5 })])
  board.pick('n1')
  const panel = await panelOf(board)
  panel.typeGoal('x')
  assert.deepEqual([panel.isNoGoal.value, panel.goal.value], [true, 'x'])
  board.pick('n2')
  await settlePromises(20)
  assert.deepEqual([panel.isNoGoal.value, panel.goal.value], [false, ''])
})

test('the panel says by which fields a tile can follow, and keeps one that is gone or further away in sight', async () => {
  const filters = [{ id: 'fwhen', kind: 'date' }, { id: 'fgone', kind: 'text' }]
  const board = await opened([numberAt({ follows: [{ filter: 'fgone', field: 'away' }] })])
  board.draft.change({ ...board.draft.content, filters })
  board.pick('n1')
  const panel = await panelOf(board)
  await settlePromises(20)
  assert.deepEqual(panel.waysOf(filters[0]), [['', 'Does not follow it'], ['day', 'day']])
  assert.deepEqual(panel.waysOf(filters[1]), [['', 'Does not follow it'], ['name', 'name'], ['away', 'A field that is not there any more']])
  assert.deepEqual([panel.fieldOf(filters[0]), panel.fieldOf(filters[1]), panel.canCompare.value], ['', 'away', false])
  board.follow('fwhen', 'day')
  assert.equal(panel.canCompare.value, true)
})

// ---- what readers can choose ----

test('a field is offered to follow by only where it is of the kind and knows every choice', () => {
  const [own, other, both] = [['draft', 'sale'], ['sale'], ['draft', 'sale', 'done']].map((keys) => fieldOf('state', 'selection', { selection: keys.map((value) => ({ value, label: value })) }))
  const choice = { kind: 'choice' }
  assert.deepEqual([own, other, both, fieldOf('paid', 'boolean')].map((field) => canFollow(choice, field, ['draft', 'sale'])), [true, false, true, false])
  assert.deepEqual([canFollow(choice, fieldOf('paid', 'boolean'), ['yes']), canFollow(choice, { ...own, searchable: false }, [])], [true, false])
  const people = { kind: 'link', model: 'res.partner' }
  assert.deepEqual([fieldOf('a', 'many2one', { model: 'res.partner' }), fieldOf('a', 'many2many', { model: 'res.partner' }), fieldOf('a', 'one2many', { model: 'res.partner' }), fieldOf('a', 'many2one', { model: 'res.users' })].map((field) => canFollow(people, field)), [true, true, false, false])
  const dated = [...FIELDS, fieldOf('another', 'date')]
  assert.equal(proposedField({ kind: 'date' }, { date: 'day' }, dated), 'day', 'the date it is about')
  assert.equal(proposedField({ kind: 'date' }, {}, dated), 'another', 'the first by its name')
  assert.equal(proposedField({ kind: 'text' }, {}, FIELDS, 'gone'), '', 'no other word will do')
  assert.equal(proposedField({ kind: 'text' }, {}, FIELDS, 'name'), 'name')
  assert.equal(proposedField(people, {}, FIELDS), 'buyer_id')
})

test('what readers can choose is added with the tiles that follow, and taken off with them, each in one step', async () => {
  const board = await opened([numberAt({ date: 'day' }), { ...numberAt(), id: 'n2', col: 4 }, tileAt('w', 1, 4)])
  const plain = contentOf(board)
  await board.addFilter('date', null)
  const [filter] = board.filters
  assert.match(filter.id, /^f[a-z0-9]{8}$/u)
  assert.deepEqual([board.draft.done.length, board.items.map((tile) => tile.follows?.length || 0), state.message.text], [1, [1, 1, 0], '2 of 2 tiles follow it. Click a tile to change that.'])
  await board.addFilter('link', { key: 'res.partner', label: 'buyer_id', field: FIELDS[2] })
  assert.deepEqual([board.filters[1].model, board.items[0].follows[1].field], ['res.partner', 'buyer_id'])
  board.sayOfFilter(filter.id, { label: 'When', start: 'month' }, 'label')
  assert.deepEqual({ ...board.filters[0] }, { ...filter, label: 'When', start: 'month' })
  board.pick('n2')
  board.follow(filter.id, '')
  assert.deepEqual([board.items[0].follows.length, board.items[1].follows.length], [2, 1])
  board.pick('n1')
  board.say({ against: 'before' })
  assert.equal(board.tile.against, 'before', 'a time readers choose will do')
  const steps = board.draft.done.length
  board.takeFilterOff(filter.id)
  assert.deepEqual([board.filters.length, board.items[0].follows.map((line) => line.field), 'against' in board.tile, board.draft.done.length], [1, ['buyer_id'], false, steps + 1])
  board.takeFilterOff(board.filters[0].id)
  assert.deepEqual(['filters' in board.draft.content, board.items.some((tile) => 'follows' in tile)], [false, false])
  assert.deepEqual(contentOf(board).items[1], plain.items[1], 'nothing is left of it')
})

test('what was done while the fields of a new filter were looked for is not taken back by it', async () => {
  const board = await opened([numberAt()])
  const adding = board.addFilter('date', null)
  board.sayAbout({ name: 'Other' })
  await adding
  assert.deepEqual([contentOf(board).name, board.filters.length], ['Other', 0])
  await board.addFilter('date', null)
  assert.deepEqual([contentOf(board).name, board.filters.length], ['Other', 1])
})

test('five things can be chosen and no more, and a new tile follows them by itself', async () => {
  const board = await opened([numberAt()])
  await inTurn(['date', 'date', 'date', 'date'], (kind) => board.addFilter(kind, null))
  await board.addFilter('text', { key: 'name', label: 'name', field: FIELDS[0] })
  assert.equal(board.filters.length, 5)
  await board.addFilter('date', null)
  assert.deepEqual([board.filters.length, state.message.text], [5, 'Readers can choose 5 things at most.'])
  await board.add('number')
  await board.addAbout(ORDERS)
  assert.deepEqual(board.tile.follows.map((line) => line.field), ['day', 'day', 'day', 'day', 'name'])
  assert.deepEqual([newId()[0], newId('f')[0]], ['t', 'f'])
})

test('what tiles are about is offered to choose by, that of most tiles first, and fields one link away by both names', async () => {
  const lines = [fieldOf('order_id', 'many2one', { model: 'sale.order', label: 'Order' }), fieldOf('part_ids', 'one2many', { model: 'sale.order', label: 'Parts' }), fieldOf('hidden_id', 'many2one', { model: 'secret' })]
  await opened()
  api.model = async (model) => {
    if (model === 'secret') {
      throw new Error('not for you')
    }
    return { fields: model === 'sale.line' ? lines : FIELDS }
  }
  const items = [numberAt(), numberAt({ id: 'n2' }), numberAt({ id: 'n3', model: 'sale.line' }), numberAt({ id: 'n4', model: 'secret' }), tileAt('w', 1, 9)]
  assert.deepEqual((await offeredFor('link', items)).map((one) => [one.key, one.times]), [['res.partner', 2], ['delivery.carrier', 2], ['res.company', 2], ['sale.order', 1]], 'and nothing this person may not read')
  assert.deepEqual((await offeredFor('choice', items)).map((one) => one.key), ['arrival', 'state'])
  assert.deepEqual(await furtherFields({ kind: 'date' }, 'sale.line'), [{ name: 'order_id.day', label: 'Order: day' }], 'a time needs a single record')
  assert.deepEqual((await furtherFields({ kind: 'text' }, 'sale.line')).map((one) => one.name), ['order_id.name', 'part_ids.name'])
})

test('a copy is made of what stands on the screen, and not while that cannot be kept', async () => {
  const board = await opened([tileAt('a', 1, 1)])
  const called = []
  const before = api.call
  api.call = async (model, ids, method, args) => {
    called.push([method, args[1]])
    return method === 'copy_dashboard' ? 9 : before(model, ids, method)
  }
  board.sayAbout({ name: 'Sold' })
  assert.equal(await board.copyOf(4, 'Copy of Sold'), '9')
  assert.deepEqual(called.map(([method]) => method), ['keep_draft', 'copy_dashboard'])
  assert.equal(await board.copyOf(5, 'Another'), '9')
  assert.equal(called.length, 3, 'of another one nothing has to be kept')
  api.call = async (model, ids, method, args) => {
    called.push([method, args[1]])
    throw new Error('no connection')
  }
  board.sayAbout({ name: 'Later' })
  await assert.rejects(board.copyOf(4, 'x'), /could not be kept/u)
  assert.equal(called.filter(([method]) => method === 'copy_dashboard').length, 2)
})

test('a copy is proposed under a name that fits, and is not made without one', async () => {
  const made = []
  globalThis.side = { copyOf: async (...said) => made.push(said) }
  const own = moduleOf('export const useSide = () => globalThis.side')
  const { setup } = await loadComponent(new URL('../../apps/studio/editor/src/dashboards/CopyDashboard.vue', import.meta.url), { '../kit/own-side.js': own })
  const told = []
  const windowOf = (called) => setup({ dashboard: 4, called }, { emit: (...said) => told.push(said), expose() {} })
  assert.deepEqual([windowOf('Sales').name.value, windowOf(' ').name.value, windowOf('x'.repeat(60)).name.value.length], ['Copy of Sales', 'Copy of Dashboard without a name', 60])
  assert.equal(windowOf(`${'x'.repeat(51)}\u{1f600}`).name.value, `Copy of ${'x'.repeat(51)}`, 'no half of a letter')
  const shown = windowOf('Sales')
  shown.name.value = '  '
  await shown.copy()
  assert.deepEqual([made.length, told.length], [0, 0])
  shown.name.value = ' Mine '
  await shown.copy()
  assert.deepEqual([made, told], [[[4, 'Mine']], [['copied', 1]]])
})

// ---- what is said and how it looks ----

test('what readers can choose is told of when it comes, goes or changes, and not once more for each tile', () => {
  const when = { id: 'fwhen', kind: 'date', label: 'When' }
  const word = { id: 'fword', kind: 'text' }
  const boardWith = (filters, follows) => ({ name: 'Sales', place: '', roles: [], ...(filters.length ? { filters } : {}), items: [numberAt(follows.length ? { follows: follows.map((filter) => ({ filter, field: 'x' })) } : {})] })
  const told = (was, now) => sentences(was, now, { placeName: String, roleName: String, isNew: false })
  assert.deepEqual(told(boardWith([], []), boardWith([when], ['fwhen'])), ['Readers can choose "When"'])
  assert.deepEqual(told(boardWith([when, word], ['fwhen', 'fword']), boardWith([when], ['fwhen'])), ['Readers cannot choose "A word" any more'])
  assert.deepEqual(told(boardWith([when], ['fwhen']), boardWith([when], [])), ['"Sold" changed: what it follows'])
  assert.deepEqual(told(boardWith([when], ['fwhen']), boardWith([{ ...when, start: 'month' }], ['fwhen'])), ['What readers can choose as "When" is called or begins otherwise'])
})

test('what is another in a tile is said by name', () => {
  const chart = { ...tileAt('c', 1, 1), type: 'chart', title: 'Orders', model: 'sale.order', by: 'state', text: undefined }
  const told = (more) => {
    const contents = [chart, { ...chart, ...more }].map((tile) => ({ name: 'Sales', place: '', roles: [], items: [tile] }))
    return sentences(...contents, { placeName: String, roleName: String, isNew: false })
  }
  assert.deepEqual(told({}), [])
  assert.deepEqual(told({ measure: 'amount', how: 'avg', by: 'day', part: 'month' }), ['"Orders" changed: what is counted, what the bars stand for'])
  assert.deepEqual(told({ rules: [['state', '=', 'sale']], drawn: 'line', then_by: 'buyer_id' }), ['"Orders" changed: how it is drawn, its colours, which records it is about'])
  assert.deepEqual([told({ title: 'Sold' }), told({ title: '' })], [['"Orders" is called "Sold"'], ['"Orders" has no title any more']])
})

test('every choice of the panel is told of when it changes', () => {
  const panel = readFileSync(new URL('../../apps/studio/editor/src/dashboards/EditTile.vue', import.meta.url), 'utf8')
  const keys = new Set([...panel.matchAll(/board\.say\(\{ ?([^}]*)\}/gu)].flatMap(([, said]) => [...said.matchAll(/(?:^|, )([a-z_]+)(?=[:,]| *$)/gu)].map(([, key]) => key)))
  assert.ok(keys.size > 14, [...keys].join())
  const tile = tileAt('a', 1, 1)
  for (const key of keys) {
    const contents = [tile, { ...tile, [key]: ['x'] }].map((one) => ({ name: '', place: '', roles: [], items: [one] }))
    assert.equal(sentences(...contents, { placeName: String, roleName: String, isNew: false }).length, 1, key)
  }
})

const STYLES = readFileSync(new URL('../../apps/studio/editor/src/dashboards/dashboard.css', import.meta.url), 'utf8')
// What the styles say of a selector, as { property: value }; `within`: of the block that begins so, where it is not said for all.
function styleOf(selector, within = '') {
  const [, block] = within ? STYLES.split(within) : ['', STYLES]
  const [rules] = within ? block.split('\n}') : [block]
  const line = rules.split('\n').find((one) => one.trim().startsWith(`${selector} {`))
  assert.ok(line, selector)
  return Object.fromEntries(/\{([^}]*)\}/u.exec(line)[1].split(';').filter((one) => one.trim()).map((one) => one.split(':').map((part) => part.trim())))
}

test('no word of a short list is cut that has room in a column, and no number at all', () => {
  const lines = STYLES.split('\n').filter((line) => line.trim().startsWith('.ds-records'))
  assert.ok(lines.every((line) => !line.includes('anywhere')))
  assert.ok(lines.some((line) => /^\.ds-records td\.number \{ white-space: nowrap; \}$/u.test(line)))
})

test('on a narrow page the name of a filter makes room for what is chosen, and what a tile does not follow is said in full', () => {
  const [name, value] = [styleOf('.ds-choose span'), styleOf('.ds-choose b')]
  assert.deepEqual(styleOf('.ds-choose :is(span, b)'), { overflow: 'hidden', 'text-overflow': 'ellipsis', 'white-space': 'nowrap' })
  const shrinks = ({ flex }) => Number(flex.split(' ')[1])
  assert.ok(shrinks(name) >= 1000 * shrinks(value), 'the name is cut first')
  assert.ok(parseFloat(name['min-width']) > 0 && parseFloat(value['min-width']) > 0, 'and something is left of both')
  const aside = styleOf('.ds-aside', '@container ds-board (max-width: 700px) {')
  assert.deepEqual([aside['white-space'], aside['overflow-wrap']], ['normal', 'anywhere'])
})

test('a change for the worse is red, also under a number, where all else is grey', () => {
  const colourOf = (selector) => styleOf(selector).color
  assert.deepEqual([colourOf('.ds-number > span'), colourOf('.ds-number > .change-less')], ['var(--ink-soft)', 'var(--danger)'])
})
