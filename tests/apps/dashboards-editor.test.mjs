// Tests the side of Studio for dashboards (apps/studio/editor/src/dashboards): what a new tile shows and where it goes, what moves up
// when one is taken off and what goes with it, what a draft is said to change, and that no number is cut. More of it is in
// studio-editor.test.mjs. The server is pretended. Run by itself: node --import ./client/tests/client-loader.mjs --test tests/apps/dashboards-editor.test.mjs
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
const { fitting, newId, newTile, rulesOf, tellingFields, withChosen } = await import('../../apps/studio/editor/src/dashboards/choices.js')
const { canFollow, furtherFields, hasTimeBefore, offeredFor, proposedField } = await import('../../apps/studio/editor/src/dashboards/filters.js')
const { firstRoom, withoutTile } = await import('../../apps/studio/editor/src/dashboards/places.js')
const { leftAtStart } = await import('../../apps/studio/editor/src/dashboards/starting.js')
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
const numberAt = (more = {}) => ({ id: 'n1', type: 'number', title: 'Sold', model: 'sale.order', col: 1, row: 1, span: 3, rows: 3, ...more })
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

// The search view of orders, as the server sends it: what it can say without knowing who asks it says as JSON as well.
const SEARCH = `<search>
  <filter name="draft" string="Quotations" domain="[('state','=','draft')]" domain-json='[["state","=","draft"]]'/>
  <filter name="sent" string="Sent" domain="[('state','=','sent')]" domain-json='[["state","=","sent"]]'/>
  <separator/>
  <filter name="due" string="Due" domain="[('day','&lt;','today')]" domain-json='[["day","&lt;","today"]]'/>
  <separator/>
  <filter name="mine" string="My Orders" domain="[('buyer_id','=',uid)]"/>
  <filter name="when" string="Ordered" date="day"/>
  <filter name="by_state" string="State" context="{'group_by': 'state'}" context-json='{"group_by": "state"}'/>
</search>`
// Pretends the windows with these numbers; the client keeps what it knows of one, so each test has numbers of its own.
function pretendScreens(actions) {
  const { model } = api
  const asks = []
  api.action = async (id) => ({ id, res_model: 'sale.order', view_mode: ['list'], views: [], search_view_id: id, domain: [], domain_text: '[]', context: {}, context_text: '{}', ...actions[id] })
  api.model = async (name, action, body) => {
    asks.push([action, body.domain])
    return action === 'get_views' ? { fields: FIELDS, views: { search: { id: 1, arch: SEARCH } } } : model(name, action, body)
  }
  return asks
}

test('a tile about a screen counts what is seen when that is opened: its filters come along as rules, and what cannot be one is named', async () => {
  const board = await opened()
  const [draft, sent, due] = [['state', '=', 'draft'], ['state', '=', 'sent'], ['day', '<', 'today']]
  const isSold = ['state', '!=', 'cancel']
  const many = Array.from({ length: 50 }, () => isSold)
  const on = (...names) => ({ context: Object.fromEntries(names.map((name) => [`search_default_${name}`, 1])) })
  const actions = {
    201: [on('draft'), [draft], ''],
    202: [{ ...on('draft'), domain: [isSold] }, [isSold, draft], ''],
    203: [on('sent', 'draft', 'due'), ['|', sent, draft, due], ''],
    204: [on('draft', 'mine'), [draft], 'My Orders'],
    205: [on('by_state', 'gone'), [], ''],
    206: [{ context: { search_default_when: 'month' } }, ['&', ['day', '>=', 'today =1d'], ['day', '<', 'today =1d +1m']], ''],
    207: [{ context: { search_default_buyer_id: 7, search_default_draft: 0 } }, [['buyer_id', 'in', [7]]], ''],
    208: [{ context: null, context_text: "{'search_default_draft': 1, 'search_default_buyer_id': uid, 'default_x': active_id}" }, [draft], 'buyer_id'],
    209: [{ ...on('draft', 'due'), domain: many }, many, 'Quotations, Due'],
    210: [on('mine'), [], 'My Orders'],
  }
  pretendScreens(Object.fromEntries(Object.entries(actions).map(([id, [said]]) => [id, said])))
  await inTurn(Object.entries(actions), async ([id, [, rules, left]]) => {
    await board.add('number')
    await board.addAbout({ ...ORDERS, action: Number(id) })
    assert.deepEqual([board.tile.rules || [], board.tile.from, (await leftAtStart(Number(id))).join(', ')], [rules, Number(id), left], id)
    board.takeOff()
  })
})

test('what a new chart shows by itself is chosen among the records the screen begins with, whatever day it names', async () => {
  const board = await opened()
  values = { arrival: 1, state: 3 }
  const asks = pretendScreens({ 221: { context: { search_default_due: 1 } } })
  await board.add('chart')
  await board.addAbout({ ...ORDERS, action: 221 })
  const domains = asks.filter(([action]) => action === 'read_group').map(([, domain]) => domain[0][2])
  assert.ok(domains.length === 2 && domains.every((day) => /^\d{4}-\d\d-\d\d$/u.test(day)), String(domains))
  assert.deepEqual([...board.tile.rules], [['day', '<', 'today']], 'the tile keeps the word: tomorrow it is another day')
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

test('taking off a number others are worked out of asks first, and takes all of them off in one step', async () => {
  const sumOf = (id, row, more) => ({ ...tileAt(id, 1, row), type: 'sum', title: id.toUpperCase(), first: 'n', how: 'plus', number: '1', text: undefined, ...more })
  const number = { ...tileAt('n', 1, 1), type: 'number', model: 'sale.order' }
  const items = [number, sumOf('s', 3), tileAt('w', 1, 5)]
  const board = await opened(items)
  const takesOff = async (id, says) => {
    board.pick(id)
    const done = board.takeOff()
    const { title, go } = state.question
    state.question.reply(says)
    await done
    return [title, go, places(board.items)]
  }
  assert.deepEqual(await takesOff('n', false), ['“S” is worked out from it. Take both off?', 'Take both off', places(items)])
  assert.deepEqual([board.picked, board.draft.done.length], ['n', 0], 'nothing was done')
  assert.deepEqual((await takesOff('n', true)).at(-1), 'w 1/1')
  assert.equal(board.draft.done.length, 1)
  await answer('undo')
  assert.equal(places(board.items), places(items))
  board.pick('s')
  board.takeOff()
  assert.deepEqual([state.question, places(board.items)], [null, 'n 1/1, w 1/3'], 'nothing is made of the sum')
  // Further away as well, and each by its name.
  const more = await opened([number, sumOf('s', 3), sumOf('t', 5, { first: 's' })])
  more.pick('n')
  more.takeOff()
  assert.deepEqual([state.question.title, state.question.go], ['These are worked out from it: “S”, “T”. Take all of them off?', 'Take all off'])
  state.question.reply(false)
  // What was done while it was asked is not taken back by the answer.
  more.pick('n')
  const done = more.takeOff()
  more.pick('t')
  more.say({ title: 'Other' })
  state.question.reply(true)
  await done
  assert.equal(more.items.length, 3)
})

test('a new number that is worked out is made of what stands there, and none is made of nothing', async () => {
  const board = await opened([tileAt('w', 1, 1)])
  await board.add('sum')
  assert.equal(board.items.length, 1)
  const filled = await opened([numberAt(), numberAt({ id: 'n2', col: 4 })])
  await filled.add('sum')
  const { first, how, second, col, row } = filled.tile
  assert.deepEqual([first, how, second, col, row], ['n1', 'plus', 'n2', 7, 1])
  filled.lost = ['n1', 'n2', filled.tile.id]
  filled.pick('n1')
  filled.say({ title: 'Sold so far' })
  assert.equal(filled.lost.length, 3, 'it is called something else only')
  filled.say({ model: 'sale.report' })
  assert.deepEqual(filled.lost, ['n2'], 'what is worked out of it is tried again as well')
})

// ---- what a number is held against ----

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
async function panelOf(board, name = 'EditTile.vue', props = {}) {
  globalThis.side = board
  const own = moduleOf('export const useSide = () => globalThis.side')
  const { setup } = await loadComponent(new URL(`../../apps/studio/editor/src/dashboards/${name}`, import.meta.url), { '../kit/own-side.js': own })
  return setup(props, { emit() {} })
}

test('a field that is chosen stands in its list also where it is gone or not offered, and nothing else is put there', async () => {
  const withGone = (lists) => Object.entries(lists).filter(([, choices]) => choices.some(([, words]) => words === 'A field that is not there any more')).map(([name]) => name).join()
  const shown = async (more) => {
    const board = await opened([numberAt({ measure: undefined, ...more })])
    board.pick('n1')
    const panel = await panelOf(board)
    await settlePromises()
    return { board, panel }
  }
  const offeredTo = async (more) => withGone((await shown(more)).panel.offered.value)
  assert.equal(await offeredTo({ type: 'chart', by: 'state' }), '')
  assert.equal(await offeredTo({ type: 'chart', by: 'gone', then_by: 'away', measure: 'lost', period: 'month', date: 'past' }), 'measures,groups,colours,dates')
  assert.equal(await offeredTo({ type: 'records', fields: ['name'], sort: 'gone' }), 'sorts')
  const table = async (more) => {
    const { board, panel } = await shown({ type: 'table', values: ['__count'], ...more })
    const { forLines, forColumns } = await panelOf(board, 'EditTable.vue', { tile: board.tile, fits: panel.fits.value })
    return withGone({ lines: forLines.value, columns: forColumns.value })
  }
  assert.equal(await table({ by: 'state' }), '')
  assert.equal(await table({ by: 'gone', across: 'away' }), 'lines,columns')
  // One that is there and not offered is called by its name.
  assert.deepEqual(withChosen([['state', 'State']], 'day', 'Day'), [['state', 'State'], ['day', 'Day']])
  assert.deepEqual([withChosen([['state', 'State']], 'state', 'x'), withChosen([['state', 'State']], undefined)], [[['state', 'State']], [['state', 'State']]])
})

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

test('the panel names the screen a tile is made from, and where that is not known the kind of its records and no screen', async () => {
  const entry = (id, name) => ({ id, name, action: { model: 'ir.actions.act_window', id, res_model: 'sale.order' }, children: [] })
  state.menus = [{ id: 1, name: 'Sales', children: [entry(231, 'My Orders'), entry(232, 'All Orders'), entry(233, 'Customers'), entry(233, 'Vendors')] }]
  const board = await opened([numberAt({ from: 232 }), numberAt({ id: 'old', col: 5 }), numberAt({ id: 'gone', col: 9, from: 999 }), tileAt('w', 1, 9), numberAt({ id: 'two', col: 5, row: 9, from: 233 })])
  pretendScreens({ 232: { context: { search_default_mine: 1 } }, 233: { context: { search_default_mine: 1 } } })
  api.describe = async (model) => ({ description: `Kind of ${model}` })
  board.pick('n1')
  const panel = await panelOf(board)
  const about = async (id) => {
    board.pick(id)
    await settlePromises(60)
    return [panel.source.value.name, ...panel.source.value.left]
  }
  assert.deepEqual([await about('n1'), await about('old'), await about('gone'), await about('w')], [['Sales / All Orders', 'My Orders'], ['Kind of sale.order'], ['Kind of sale.order'], ['']])
  assert.deepEqual(await about('two'), ['Kind of sale.order', 'My Orders'], 'two entries open the same screen, and it is not known which was chosen')
  api.describe = async () => {
    throw new Error('not for you')
  }
  assert.deepEqual([await about('old'), await about('n1')], [[''], ['Sales / All Orders', 'My Orders']])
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

// ---- where it stands ----

const menuAt = (menu, name) => ({ at: { menu }, name })
const PLACES = [
  { place: 'sale.menu_root', name: 'Sales', groups: [{ ...menuAt('sale.menu_orders', 'Orders'), after: [menuAt('sale.menu_late', 'Late'), menuAt(41, 'This one')] }, { at: { entry: 'studio_g' }, name: 'Mine', after: [] }], after: [menuAt('sale.menu_orders', 'Orders'), menuAt(41, 'This one'), menuAt(42, 'Another')] },
  { place: 20, name: 'Rentals', groups: [], after: [menuAt(43, 'Bikes')] },
]
// The panel of a dashboard that stands so, and what its two lists offer: the words, and which of them is chosen.
async function standingPanel(where) {
  const board = await opened()
  Object.assign(board, { places: PLACES, all: [{ id: 4, name: 'Sales', state: 'shown', tag: 'studio.dashboard.4', menu: 41 }] })
  board.sayAbout(where)
  const panel = await panelOf(board, 'DashboardSettings.vue')
  const shown = ({ value: { chosen, choices } }) => choices.map(([at, words]) => (at === chosen ? `[${words}]` : words)).join(', ')
  return { board, panel, lists: () => [shown(panel.groups), shown(panel.order)], said: () => (({ place, under, after, first }) => JSON.stringify({ place, under, after, first }))(contentOf(board)) }
}

test('the panel offers the groups of an app where it has any, and what one can stand after there, never the dashboard itself', async () => {
  const { panel, lists } = await standingPanel({ place: 'sale.menu_root' })
  assert.deepEqual(lists(), ['[In the menu itself], Orders, Mine', '[At the end], At the beginning, After Orders, After Another'])
  assert.deepEqual([panel.hasGroups.value, panel.standing.value.isThere], [true, true])
  const inGroup = await standingPanel({ place: 'sale.menu_root', under: { menu: 'sale.menu_orders' }, first: true })
  assert.deepEqual(inGroup.lists(), ['In the menu itself, [Orders], Mine', 'At the end, [At the beginning], After Late'])
  const inOwn = await standingPanel({ place: 'sale.menu_root', under: { entry: 'studio_g' } })
  assert.deepEqual(inOwn.lists(), ['In the menu itself, Orders, [Mine]', '[At the end], At the beginning'])
  const without = await standingPanel({ place: 20, after: { menu: 43 } })
  assert.deepEqual([without.panel.hasGroups.value, without.lists()[1]], [false, 'At the end, At the beginning, [After Bikes]'])
})

test('on the home screen there is no group, and one stands after apps', async () => {
  const { panel, lists } = await standingPanel({ after: { menu: 20 } })
  assert.deepEqual([panel.hasGroups.value, panel.standing.value.isInApp, lists()[1]], [false, false, 'At the end, At the beginning, After Sales, [After Rentals]'])
})

test('what is not there any more is said, and nothing is offered that would not be so', async () => {
  const gone = await standingPanel({ place: 'sale.menu_root', after: { menu: 'sale.menu_gone' } })
  assert.deepEqual([gone.lists()[1], gone.panel.isNeighbourGone.value], ['At the end, At the beginning, After Orders, After Another, [After something that is not there]', true])
  gone.board.sayAbout(gone.panel.order.value.says[0]) // a list says nothing when what is chosen is chosen again, so this is another line
  assert.deepEqual([gone.said(), gone.lists()[1].startsWith('[At the end]')], ['{"place":"sale.menu_root"}', true])
  const others = await inTurn([{ first: true }, {}, { after: { menu: 42 } }], (where) => standingPanel({ place: 'sale.menu_root', ...where }))
  assert.deepEqual(others.map((one) => one.panel.isNeighbourGone.value), [false, false, false])
  const { panel, lists } = await standingPanel({ place: 20, under: { entry: 'studio_g' }, first: true })
  assert.deepEqual([panel.hasGroups.value, panel.standing.value.isThere, lists()[0]], [true, false, 'In the menu itself, [In a part of the menu that is not there for you]'])
  const away = await standingPanel({ place: 'gone.menu', under: { menu: 'gone.group' } })
  assert.deepEqual([away.panel.hasGroups.value, away.panel.standing.value.isThere], [false, false])
})

test('another app, and another group, begin at the end, and one thing is said of the order', async () => {
  const { board, panel, said } = await standingPanel({ place: 'sale.menu_root', under: { menu: 'sale.menu_orders' }, after: { menu: 'sale.menu_late' } })
  const choose = (list, at) => board.sayAbout(list.value.says[at])
  choose(panel.order, 1)
  assert.equal(said(), '{"place":"sale.menu_root","under":{"menu":"sale.menu_orders"},"first":true}')
  choose(panel.order, 2)
  assert.equal(said(), '{"place":"sale.menu_root","under":{"menu":"sale.menu_orders"},"after":{"menu":"sale.menu_late"}}')
  choose(panel.groups, 2)
  assert.equal(said(), '{"place":"sale.menu_root","under":{"entry":"studio_g"}}')
  choose(panel.order, 1)
  choose(panel.groups, 0)
  assert.equal(said(), '{"place":"sale.menu_root"}')
  choose(panel.order, 3)
  choose(panel.order, 0)
  assert.equal(said(), '{"place":"sale.menu_root"}')
  choose(panel.groups, 1)
  panel.setPlace('2') // a list gives back words
  assert.equal(said(), '{"place":20}')
})

test('each choice of where it stands has words, and the order is said where it alone is another', async () => {
  const { board } = await standingPanel({ place: 'sale.menu_root' })
  const group = { under: { menu: 'sale.menu_orders' } }
  const told = (was, now) => {
    Object.assign(board.draft, { published: { number: 1, content: { name: 'Sales', place: 'sale.menu_root', roles: [], items: [], ...was } }, content: { name: 'Sales', place: 'sale.menu_root', roles: [], items: [], ...now } })
    return board.sentences().join('; ')
  }
  assert.equal(told({}, {}), '')
  assert.equal(told({}, { first: true }), 'It stands in the menu of Sales, at the beginning')
  assert.equal(told({ first: true }, {}), 'It stands in the menu of Sales, at the end')
  assert.equal(told({}, { after: { menu: 42 } }), 'It stands in the menu of Sales, after Another')
  assert.equal(told({}, group), 'It stands in the menu of Sales, under Orders')
  assert.equal(told({}, { ...group, after: { menu: 'sale.menu_late' } }), 'It stands in the menu of Sales, under Orders, after Late')
  assert.equal(told({ ...group, first: true }, group), 'It stands in the menu of Sales, under Orders, at the end')
  assert.equal(told({ ...group, first: true }, {}), 'It stands in the menu of Sales')
  assert.equal(told({}, { place: '', after: { menu: 20 } }), 'It stands on the home screen, after Rentals')
  assert.equal(told({}, { after: { menu: 'sale.menu_gone' } }), 'It stands in the menu of Sales, at the end')
  assert.equal(told({}, { under: { entry: 'studio_x' }, first: true }), 'It stands in the menu of Sales, in a part that is not there')
  assert.equal(told({}, { place: 'gone.menu', first: true }), 'It stands in the menu of an app that is not there')
  board.draft.published = { number: 0, content: null }
  board.draft.content = { ...board.draft.content, place: 'sale.menu_root', ...group, first: true }
  assert.deepEqual(board.sentences(), ['The dashboard "Sales" appears in the menu of Sales, under Orders, at the beginning, for everybody'])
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
  const panel = ['EditTile', 'EditTable', 'EditSum'].map((name) => readFileSync(new URL(`../../apps/studio/editor/src/dashboards/${name}.vue`, import.meta.url), 'utf8')).join('\n')
  const keys = new Set([...panel.matchAll(/board\.say\(\{ ?([^}]*)\}/gu)].flatMap(([, said]) => [...said.matchAll(/(?:^|, )([a-z_]+)(?=[:,]| *$)/gu)].map(([, key]) => key)))
  assert.ok(keys.size > 20 && ['across', 'across_part', 'values', 'first', 'second', 'number'].every((key) => keys.has(key)), [...keys].join())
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
