// Tests what readers can choose for a whole dashboard of Studio (apps/studio/editor/src/dashboards): the address it stands in, what it does
// to the question of a tile, and the numbers a tile is compared with. The server is pretended. Run by itself:
//   node --import ./client/tests/client-loader.mjs --test tests/apps/dashboards-filters.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, mock, test } from 'node:test'

import { nextTick, shallowReactive } from 'vue'
import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { settlePromises } from '../../client/tests/waiting.js'

globalThis.localStorage = { getItem: () => null, setItem() {} } // the client reads its language as it starts
const { api, session } = await import('@client/server/api.js')
const { setFormats } = await import('@client/server/moments.js')
const { forgetFields } = await import('@client/shared/exchange.js')
const { state } = await import('@client/shared/store.js')
const load = (name) => import(`../../apps/studio/editor/src/dashboards/${name}`)
const { askedFor, chosenFrom, completed, conditionsOf, knownFields, partFor, queryOf, startOf, wordsFor } = await load('chosen.js')
const { canMove, comparedWith, isTime, movedBy, periodDomain, timeName, todayFace } = await load('periods.js')
const { addressOf, askedBy, questionOf, readTile } = await load('reading.js')
const { default: NumberTile } = await load('NumberTile.vue')
const { default: DashboardFilters } = await load('DashboardFilters.vue')
const { default: FilterWindow } = await load('FilterWindow.vue')

const fieldOf = (name, type, more = {}) => ({ name, type, label: name, sortable: true, searchable: true, ...more })
const STATES = { selection: [{ value: 'sale', label: 'Sold' }, { value: 'a,b%', label: 'Odd' }] }
const FIELDS = {
  'sale.order': [fieldOf('day', 'date', { label: 'Day' }), fieldOf('due', 'date'), fieldOf('moment', 'datetime'), fieldOf('amount', 'float'), fieldOf('state', 'selection', STATES), fieldOf('paid', 'boolean'), fieldOf('buyer_id', 'many2one', { model: 'res.partner', label: 'Buyer' }), fieldOf('seller_id', 'many2one', { model: 'res.users' }), fieldOf('note', 'char')],
  'sale.line': [fieldOf('order_id', 'many2one', { model: 'sale.order', label: 'Order' })],
}
const ORDERS = Object.fromEntries(FIELDS['sale.order'].map((field) => [field.name, field]))
const WHEN = { id: 'fwhen', kind: 'date', name: 'When' }
const BUYER = { id: 'fbuyer', kind: 'link', model: 'res.partner', name: 'Buyer' }
const SELLER = { id: 'fseller', kind: 'link', model: 'res.users', name: 'Seller' }
const STATE = { id: 'fstate', kind: 'choice', name: 'State', choices: [['sale', 'Sold'], ['a,b%', 'Odd']] }
const WORD = { id: 'fword', kind: 'text', name: 'Word' }
const ALL = [WHEN, BUYER, SELLER, STATE, WORD]
const face = (day) => Date.parse(`${day}T00:00:00Z`)
const TODAY = face('2026-12-24')
const tileOf = (follows, more = {}) => ({ type: 'number', model: 'sale.order', follows: Object.entries(follows).map(([filter, field]) => ({ filter, field })), ...more })
const onlyChosen = (more) => ({ ...chosenFrom('', ALL), ...more })
// Where there is no page around a component, it is on it at once.
const mounted = moduleOf(`export * from '${import.meta.resolve('vue')}'\nexport const onMounted = (work) => work()\nexport const onBeforeUnmount = () => {}`)
const stillClock = moduleOf(`import { ref } from '${import.meta.resolve('vue')}'\nexport const useToday = () => ref(${Date.parse('2026-12-24T00:00:00Z')})`) // in place of today.js
const context = { emit() {}, expose() {} }

beforeEach(() => {
  mock.timers.reset()
  Object.assign(state, { menus: [], names: {} })
  session.user = { uid: 7, name: 'Anna', companies: [{ id: 1 }] }
  forgetFields()
  api.model = async (model, action) => {
    if (action !== 'fields_get' || !FIELDS[model]) {
      throw new Error('not for you')
    }
    return { fields: FIELDS[model] }
  }
})

// ---- times ----

const nameOfDays = ([from, to]) => `${new Date(from).toISOString().slice(0, 10)} ${new Date(to - 86400000).toISOString().slice(0, 10)}`
const compared = (day, time, against = 'before') => {
  const other = comparedWith(time, against, face(day))
  return other && nameOfDays(other.ends) + (other.soFar ? ` / ${nameOfDays(other.soFar)}` : '')
}

test('a time is compared with the one before it, and one that is running only as far as it is over', () => {
  const expected = [ // the day it is, the time, the one before from its first to its last day / as much of the one looked at
    ['2026-03-31', 'month', '2026-02-01 2026-02-28 / 2026-03-01 2026-03-31', 'last_day'],
    ['2026-03-30', 'month', '2026-02-01 2026-02-28 / 2026-03-01 2026-03-30'],
    ['2028-03-30', 'month', '2028-02-01 2028-02-29 / 2028-03-01 2028-03-30'],
    ['2026-02-28', 'month', '2026-01-01 2026-01-28', 'last_day'],
    ['2026-02-15', 'month', '2026-01-01 2026-01-15 / 2026-02-01 2026-02-15'],
    ['2027-01-01', 'today', '2026-12-31 2026-12-31'],
    ['2027-01-01', 'week', '2026-12-21 2026-12-25 / 2026-12-28 2027-01-01'],
    ['2027-01-03', 'week', '2026-12-21 2026-12-27'], // a Sunday: all of it is over
    ['2027-01-04', 'week', '2026-12-28 2026-12-28 / 2027-01-04 2027-01-04'],
    ['2027-01-01', 'month', '2026-12-01 2026-12-01 / 2027-01-01 2027-01-01'],
    ['2026-05-31', 'quarter', '2026-01-01 2026-02-28 / 2026-04-01 2026-05-31'],
    ['2028-02-29', 'year', '2027-01-01 2027-02-28 / 2028-01-01 2028-02-29'],
    ['2026-03-31', 'last_month', '2026-01-01 2026-01-31'],
    ['2026-03-31', 'last_30', '2026-01-31 2026-03-01'],
    ['2026-12-31', 'last_365', '2025-01-01 2025-12-31'],
    ['2026-12-31', 'next_7', '2026-12-24 2026-12-30'],
    ['2026-12-31', '2026-02-01~2026-02-28', '2026-01-01 2026-01-31'], // a month as a whole
    ['2026-12-31', '2026-04-01~2026-06-30', '2026-01-01 2026-03-31'],
    ['2026-12-31', '2026-02-02~2026-02-28', '2026-01-06 2026-02-01'], // as many days
    ['2026-12-31', '2026-02-01~2026-04-30', '2025-11-04 2026-01-31'], // three months that are no quarter
    ['2026-12-24', '2026-12-01~2026-12-31', '2026-11-01 2026-11-24 / 2026-12-01 2026-12-24'], // chosen by its days, and running all the same
    ['2026-12-24', '2026-12-21~2026-12-27', '2026-12-14 2026-12-17 / 2026-12-21 2026-12-24'],
  ]
  assert.deepEqual(expected.map(([day, time]) => [day, time, compared(day, time)]), expected.map(([day, time, said, isOver]) => [day, time, isOver ? said.split(' / ')[0] : said]))
  assert.deepEqual(['', 'any', 'late'].map((time) => compared('2026-12-31', time)), [null, null, null])
})

test('a year earlier it is the same days, and a week begins on the same day of the week', () => {
  const expected = [
    ['2028-02-29', 'today', '2027-02-28 2027-02-28'],
    ['2028-02-29', 'month', '2027-02-01 2027-02-28'],
    ['2026-12-24', 'month', '2025-12-01 2025-12-24 / 2026-12-01 2026-12-24'],
    ['2026-12-24', 'week', '2025-12-22 2025-12-25 / 2026-12-21 2026-12-24'],
    ['2026-12-24', 'year', '2025-01-01 2025-12-24 / 2026-01-01 2026-12-24'],
    ['2028-03-15', 'last_month', '2027-02-01 2027-02-28'],
    ['2026-12-24', 'last_30', '2025-11-25 2025-12-24'],
    ['2026-12-24', '2027-02-01~2027-02-28', '2026-02-01 2026-02-28'],
    ['2026-12-24', '2028-02-29~2028-03-02', '2027-02-28 2027-03-02'],
    ['2026-12-24', '2026-11-02~2026-11-08', '2025-11-03 2025-11-09'], // from a Monday to a Sunday it is a week, also where that is over
    ['2026-12-24', '2028-02-28~2028-03-05', '2027-03-01 2027-03-07'], // seven days, with a 29 February among them
    ['2026-12-24', '2026-11-03~2026-11-09', '2025-11-03 2025-11-09'], // seven days from a Tuesday are none
  ]
  assert.deepEqual(expected.map(([day, time]) => [day, time, compared(day, time, 'year')]), expected)
})

test('what a time is compared with is called what it is', () => {
  const called = (time, how = 'before', day = '2026-12-24') => comparedWith(time, how, face(day)).words
  const running = { today: 'yesterday', week: 'last week up to the same day', month: 'last month up to the same day', quarter: 'last quarter up to the same day', year: 'last year up to the same day' }
  assert.deepEqual(Object.fromEntries(Object.keys(running).map((time) => [time, called(time)])), running)
  const over = { last_month: 'the month before', '2026-04-01~2026-06-30': 'the quarter before', '2025-01-01~2025-12-31': 'the year before', '2026-11-03~2026-11-03': 'the day before', '2026-11-03~2026-11-04': 'the 2 days before', last_30: 'the 30 days before', '2026-02-01~2026-04-30': 'the 89 days before' }
  assert.deepEqual(Object.fromEntries(Object.keys(over).map((time) => [time, called(time)])), over)
  assert.deepEqual([called('month', 'year'), called('month', 'year', '2026-12-31'), called('last_month', 'year')], ['a year earlier up to the same day', 'a year earlier', 'a year earlier'])
  assert.equal(called('2026-12-01~2026-12-31'), running.month, 'also where its days were chosen')
})

test('no day is asked for that cannot be written', () => {
  const asked = (time) => periodDomain(ORDERS.day, time, TODAY)
  assert.deepEqual([asked('2026-12-01~9999-12-31'), asked('2026-12-01~9999-12-30')], [[['day', '>=', '2026-12-01']], [['day', '>=', '2026-12-01'], ['day', '<', '9999-12-31']]])
})

test('the time compared with begins and ends when its days do, also where the clocks were changed in between', () => {
  try {
    setFormats({ tz: 'Europe/Berlin' })
    const today = todayFace(Date.parse('2026-03-30T10:00:00Z')) // the day after
    const { ends } = comparedWith('today', 'before', today)
    const moments = questionOf({ rules: [] }, ORDERS, today).during([]).concat(periodDomain(ORDERS.moment, `${nameOfDays(ends).replace(' ', '~')}`, today))
    assert.deepEqual(moments.map(([, , moment]) => moment), ['2026-03-28 23:00:00', '2026-03-29 22:00:00'], '23 hours')
  } finally {
    setFormats({})
  }
})

test('a time moves to the one before and after, and is a period again where it is one', () => {
  const moves = [['month', -1, 'last_month'], ['2026-11-01~2026-11-30', 1, 'month'], ['last_month', 1, 'month'], ['last_month', -1, '2026-10-01~2026-10-31'], ['2026-10-01~2026-10-31', 1, 'last_month'], ['month', 1, '2027-01-01~2027-01-31'], ['quarter', -1, '2026-07-01~2026-09-30'], ['year', -1, '2025-01-01~2025-12-31'], ['today', -1, '2026-12-23~2026-12-23'], ['week', -1, '2026-12-14~2026-12-20'], ['2026-12-14~2026-12-20', 1, 'week'], ['2026-11-03~2026-11-09', 1, '2026-11-10~2026-11-16'], ['9999-12-01~9999-12-31', 1, '9999-12-01~9999-12-31']]
  assert.deepEqual(moves.map(([time, by]) => [time, by, movedBy(time, by, TODAY)]), moves)
  assert.deepEqual(['month', 'last_month', '2026-11-03~2026-11-09', 'last_30', 'late', 'any', ''].map(canMove), [true, true, true, false, false, false, false])
  assert.deepEqual(['2026-11-01~2026-11-30', '2026-07-01~2026-09-30', '2025-01-01~2025-12-31', 'month', 'any', '2026-12-23~2026-12-23'].map(timeName), ['November 2026', 'Q3 2026', '2025', 'This month', 'At any time', 'December 23, 2026'])
  assert.match(timeName('2026-11-03~2026-11-09'), /November 3\s–\s9, 2026/u)
})

test('from one day to another is a time only where both are days and in their order', () => {
  assert.deepEqual(['2026-02-28~2026-02-28', '2026-02-29~2026-03-01', '2028-02-29~2028-03-01', '2026-03-02~2026-03-01', '2026-13-01~2026-13-02', '2026-1-1~2026-1-2', '2026-01-01', 'decade', '0999-01-01~0999-01-02', '2026-01-01~2026-01-02~2026-01-03'].map(isTime), [true, false, true, false, false, false, false, false, false, false])
})

// ---- the address ----

test('what is chosen comes back out of the address as it went in, beside all else that stands there', () => {
  const chosen = { fwhen: '2026-01-01~2026-03-31', fbuyer: [14, 15], fseller: ['me'], fstate: ['sale', 'a,b%'], fword: 'oak & 100% ü=?' }
  const query = queryOf('m=9&x=1%20a', chosen, ALL)
  assert.ok(query.startsWith('m=9&x=1%20a&fwhen=2026-01-01~2026-03-31&fbuyer=14,15&fseller=me&fstate=sale,a%2Cb%25&'), query)
  assert.deepEqual(chosenFrom(query, ALL), chosen)
  assert.deepEqual(chosenFrom(queryOf(query, onlyChosen({ fwhen: 'month' }), ALL), ALL), onlyChosen({ fwhen: 'month' }))
  assert.equal(queryOf(query, chosenFrom('', ALL), ALL), 'm=9&x=1%20a', 'what stands at its start is left out')
  assert.equal(queryOf('', chosenFrom('', ALL), ALL), '')
})

test('a filter begins as its maker said until something is chosen, and can be taken off', () => {
  const filters = [{ ...WHEN, start: 'month' }, { ...SELLER, start: 'me' }, { ...STATE, start: 'sale' }]
  assert.deepEqual(chosenFrom('', filters), { fwhen: 'month', fseller: ['me'], fstate: ['sale'] })
  const off = { fwhen: '', fseller: [], fstate: [] }
  assert.equal(queryOf('', off, filters), 'fwhen=&fseller=&fstate=')
  assert.deepEqual(chosenFrom('fwhen=&fseller=&fstate=', filters), off)
  assert.deepEqual(startOf({ ...STATE, start: 'gone' }), [], 'a choice that is gone is none')
  assert.deepEqual(startOf({ ...STATE, choices: [], start: 'sale' }), ['sale'], 'where nothing is known of them it stays')
})

test('what no filter could have chosen is as if it did not stand in the address', () => {
  const many = (count) => Array.from({ length: count }, (_, at) => at + 1).join(',')
  const wrong = ['fwhen=decade', 'fwhen=2026-02-30~2026-03-01', 'fwhen=%E0%A4%A', 'fbuyer=me', 'fbuyer=1,x', 'fbuyer=0', 'fbuyer=-1', 'fbuyer=1.5', 'fbuyer=1,,2', `fbuyer=${many(21)}`, 'fbuyer=9999999999999999', 'fseller=me,1', 'fstate=gone', 'fstate=%', `fword=${'x'.repeat(101)}`, 'fword=%20', 'fgone=1', 'fwhen', '&&=', 'FWHEN=month']
  for (const query of wrong) {
    assert.deepEqual(chosenFrom(query, ALL), chosenFrom('', ALL), query)
  }
  assert.equal(chosenFrom(`fbuyer=${many(20)}`, ALL).fbuyer.length, 20)
  assert.equal(chosenFrom(`fword=${'x'.repeat(100)}`, ALL).fword.length, 100)
  assert.deepEqual(chosenFrom('fbuyer=3%2C4,3', ALL).fbuyer, [3, 4], 'a letter program may have written the comma so')
  assert.deepEqual(chosenFrom('fstate=sale,gone', ALL).fstate, ['sale'])
})

test('no name of a record stands in an address, also not in that of the list behind a tile', () => {
  state.names = { 'res.partner': { 14: 'Secret & Sons', 15: '#15' } }
  assert.equal(wordsFor(BUYER, [14]), 'Secret & Sons')
  assert.equal(wordsFor(BUYER, [15]), 'A record you cannot see')
  const { picked } = partFor(tileOf({ fbuyer: 'buyer_id', fwhen: 'day' }), ALL, onlyChosen({ fbuyer: [14], fwhen: 'month' }))
  assert.deepEqual(picked.map((one) => one.words), ['This month', 'Buyer'])
  assert.ok(!queryOf('', onlyChosen({ fbuyer: [14] }), ALL).includes('Secret'))
})

test('what is chosen is said in words', () => {
  state.names = { 'res.partner': { 1: 'Ada', 2: 'Bo', 3: 'Cy' } }
  assert.deepEqual([wordsFor(WHEN, ''), wordsFor(BUYER, []), wordsFor(STATE, []), wordsFor(WORD, '')], ['As each tile says', 'Everybody', 'All', 'All'])
  assert.deepEqual([wordsFor(BUYER, [1, 2]), wordsFor(BUYER, [1, 2, 3]), wordsFor(SELLER, ['me']), wordsFor(STATE, ['a,b%']), wordsFor(WORD, 'oak')], ['Ada, Bo', 'Ada, Bo and 1 more', 'You', 'Odd', '"oak"'])
})

// ---- what it does to a tile ----

test('the rules of a tile count whatever is chosen, and its own period unless another time of the same date is', () => {
  const rules = [['state', '=', 'sale']]
  const month = [['day', '>=', '2026-12-01'], ['day', '<', '2027-01-01']]
  const during = (chosen, follows, more = {}) => {
    const tile = tileOf(follows, { rules, date: 'day', period: 'month', ...more })
    return questionOf(tile, ORDERS, TODAY, partFor(tile, ALL, onlyChosen(chosen)).picked).domain
  }
  assert.deepEqual(during({}, { fwhen: 'day' }), [...rules, ...month])
  assert.deepEqual(during({ fwhen: 'today' }, { fwhen: 'day' }), [...rules, ['day', '>=', '2026-12-24'], ['day', '<', '2026-12-25']], 'in its place')
  assert.deepEqual(during({ fwhen: 'any' }, { fwhen: 'day' }), rules)
  assert.deepEqual(during({ fwhen: 'late' }, { fwhen: 'due' }), [...rules, ...month, ['due', '<', '2026-12-24']], 'of another date it counts as well')
  assert.deepEqual(during({ fwhen: 'today' }, {}), [...rules, ...month], 'one it does not follow is nothing to it')
  assert.deepEqual(during({ fwhen: '2026-01-01~2026-01-31' }, { fwhen: 'day' }, { period: '', date: '' }), [...rules, ['day', '>=', '2026-01-01'], ['day', '<', '2026-02-01']])
  assert.deepEqual(during({ fbuyer: [14, 15], fseller: ['me'], fstate: ['sale'], fword: 'oak' }, { fbuyer: 'buyer_id', fseller: 'seller_id', fstate: 'state', fword: 'note' }, { period: '', date: '' }), [...rules, ['buyer_id', 'in', [14, 15]], ['seller_id', 'in', [7]], ['state', 'in', ['sale']], ['note', 'ilike', 'oak']])
})

test('a choice of yes and no is asked for as such, and both of them ask for nothing', () => {
  const asked = (value) => conditionsOf({ kind: 'choice', field: 'paid', value }, ORDERS, TODAY)
  assert.deepEqual([asked(['yes']), asked(['no']), asked(['yes', 'no'])], [[['paid', '=', true]], [['paid', '=', false]], []])
})

test('a tile says what it does not follow only while that is chosen, and is narrowed by what it follows alone', () => {
  const tile = tileOf({ fwhen: 'day' })
  const started = [{ ...WHEN, start: 'month' }, STATE]
  const partOf = (query, one = tile) => {
    const { aside, narrowed } = partFor(one, started, chosenFrom(query, started))
    return [aside, narrowed]
  }
  assert.deepEqual([partOf(''), partOf('fstate=sale'), partOf('fwhen=today'), partOf('fwhen='), partOf('fwhen=month')], [[[], false], [['State'], false], [[], true], [[], true], [[], false]])
  assert.deepEqual(partOf('fstate=sale', { type: 'words', text: 'x' }), [[], false], 'words are about nothing')
  const asked = (chosen) => askedFor(partFor(tile, ALL, onlyChosen(chosen)).picked)
  assert.equal(asked({ fstate: ['sale'] }), asked({}), 'what it does not follow does not make it ask')
  assert.notEqual(asked({ fwhen: 'today' }), asked({}))
  assert.equal(askedBy({ ...tile, goal: '5', less: true }), askedBy(tile), 'a goal is not asked for')
  assert.notEqual(askedBy({ ...tile, against: 'year' }), askedBy(tile))
})

test('what is known of a filter comes from the first tile that follows it, one link away as well', async () => {
  const items = [{ ...tileOf({ fwhen: 'due', fstate: 'state' }), row: 5, col: 1 }, { type: 'number', model: 'sale.line', row: 1, col: 1, follows: [{ filter: 'fwhen', field: 'order_id.day' }] }]
  const [when, own, choice, lost, idle] = await completed([{ id: 'fwhen', kind: 'date' }, { id: 'fwhen', kind: 'date', label: 'Mine' }, { id: 'fstate', kind: 'choice' }, { id: 'flost', kind: 'link', model: 'x' }, { id: 'fidle', kind: 'text' }], [...items, { type: 'number', model: 'gone', row: 9, col: 1, follows: [{ filter: 'flost', field: 'a' }] }])
  assert.deepEqual([when.name, own.name, choice.name, choice.choices, lost.name, idle.name], ['Order: Day', 'Mine', 'state', [['sale', 'Sold'], ['a,b%', 'Odd']], 'A record', 'A word'])
  assert.deepEqual([when.isKnown, lost.isKnown, idle.isKnown], [true, false, false])
  const known = await knownFields('sale.line', ['order_id.day', 'order_id.gone', 'no_such.day'])
  assert.deepEqual(Object.keys(known), ['order_id', 'order_id.day'])
})

// ---- a number beside another ----

async function readAgainst(answers, tile, picked = []) {
  const asked = []
  const said = await readTile(async (_, { domain }) => {
    asked.push(domain.map(([, , value]) => value).join(' '))
    return { groups: [[answers[asked.length - 1]]] }
  }, { type: 'number', model: 'sale.order', measure: 'amount', ...tile }, ORDERS, TODAY, picked)
  return { said, asked }
}

test('a number asks for the time before, and for as much of its own only while that is running', async () => {
  const month = await readAgainst([50, 40, 44], { date: 'day', period: 'month', against: 'before' })
  assert.deepEqual(month.asked, ['2026-12-01 2027-01-01', '2026-11-01 2026-11-25', '2026-12-01 2026-12-25'])
  assert.deepEqual([month.said.value, month.said.compared], [50, { was: 40, now: 44, words: 'last month up to the same day' }])
  const last = await readAgainst([50, 40], { date: 'day', period: 'last_month', against: 'before' })
  assert.deepEqual([last.asked.length, last.said.compared], [2, { was: 40, now: 50, words: 'the month before' }])
  const none = await readAgainst([50], { against: 'before' })
  assert.deepEqual([none.asked.length, none.said.compared], [1, null], 'without a time nothing is compared')
  const chosen = await readAgainst([50, 40], { against: 'before' }, [{ kind: 'date', field: 'due', value: '2026-11-03~2026-11-09' }])
  assert.deepEqual([chosen.asked, chosen.said.time], [['2026-11-03 2026-11-10', '2026-10-27 2026-11-03'], '2026-11-03~2026-11-09'], 'one that is chosen is compared')
  const other = await readAgainst([50, 40, 45], { date: 'day', period: 'month', against: 'before' }, [{ kind: 'date', field: 'due', value: 'today' }])
  assert.equal(other.asked[1], '2026-11-01 2026-11-25 2026-12-24 2026-12-25', 'its own time is compared, and the other counts in both')
  assert.deepEqual((await readAgainst([null, null], { how: 'avg', date: 'day', period: 'last_month', against: 'year' })).said.compared, { was: null, now: null, words: 'a year earlier' })
})

test('two times of one date both count, a real one is what the tile is about, and nothing is compared then', async () => {
  const timed = (field, value) => ({ kind: 'date', field, value })
  const asked = (...picked) => questionOf({ rules: [] }, ORDERS, TODAY, picked)
  const [any, today, month] = ['any', 'today', 'month'].map((value) => timed('day', value))
  const days = { today: [['day', '>=', '2026-12-24'], ['day', '<', '2026-12-25']], month: [['day', '>=', '2026-12-01'], ['day', '<', '2027-01-01']] }
  assert.deepEqual([asked(any, today), asked(today, any)].map(({ time, isCut, domain }) => [time.value, isCut, domain]), [['today', false, days.today], ['today', false, days.today]], '"at any time" takes nothing from the other')
  assert.deepEqual([asked(any).time.value, asked(any).domain], ['any', []])
  assert.deepEqual([asked(month, today).isCut, asked(month, today).domain], [true, [...days.month, ...days.today]])
  assert.equal(asked(month, timed('due', 'today')).isCut, false, 'one of another date can stand beside any time')
  const cut = await readAgainst([50], { against: 'before' }, [month, today])
  assert.deepEqual([cut.asked.length, cut.said.compared], [1, null], 'nothing of last month is also of today')
})

const drawNumber = (tile, said, narrowed = false) => {
  const { change, goal, lines } = NumberTile.setup({ tile, said: { measure: { field: null }, time: '', compared: null, ...said }, narrowed, canOpen: false }, context)
  return { change: change.value, goal: goal.value, lines: lines.value }
}
const against = (was, now) => ({ value: 9, compared: { was, now, words: 'yesterday' } })

test('a comparison says which way it went without a colour, and is worse where less was wanted', () => {
  const worded = (tile, was, now) => {
    const { arrow, words, spoken, isWorse } = drawNumber(tile, against(was, now)).change
    return [arrow, words, spoken, isWorse]
  }
  assert.deepEqual(worded({}, 40, 45), ['↑', '\u200e+12.5% against yesterday', '12.5% more than yesterday', false])
  assert.deepEqual(worded({}, 40, 35), ['↓', '\u200e-12.5% against yesterday', '12.5% less than yesterday', true])
  assert.deepEqual([worded({ less: true }, 40, 45)[3], worded({ less: true }, 40, 35)[3]], [true, false])
  assert.deepEqual([worded({}, 40, 40), worded({ less: true }, 40, 40)[3]], [['→', '\u200e0.0% against yesterday', 'As much as yesterday', false], false])
  for (const [was, now] of [[0, 5], [null, 5], [null, null]]) {
    assert.deepEqual(worded({}, was, now), ['', 'Nothing yesterday to compare with', 'Nothing yesterday to compare with', false])
  }
  assert.equal(drawNumber({}, against(40, 45)).change.both, '40 then, 45 now')
  const none = drawNumber({}, against(5, null))
  assert.deepEqual([none.change, none.lines], [null, 0], 'there was something yesterday, there is only nothing so far')
  const asMuch = ['→', '\u200e0.0% against yesterday', 'As much as yesterday', false]
  assert.deepEqual([worded({}, 1000000, 1000300), worded({ less: true }, 1000000, 1000300), worded({}, 1000000, 999700)], [asMuch, asMuch, asMuch], 'what reads as nothing went nowhere')
  assert.deepEqual(worded({}, 1000, 1001).slice(0, 2), ['↑', '\u200e+0.1% against yesterday'])
  assert.deepEqual(drawNumber({ goal: '5' }, { ...against(1, 2), value: null }), { change: null, goal: null, lines: 0 }, 'of no number nothing is said')
})

test('a goal says how much of it there is, not more than there is, and goes while somebody looks at a part', () => {
  const said = (goal, value, more = {}) => drawNumber({ goal, ...more }, { value }).goal
  assert.deepEqual([said('50000', 48210), said('50000', 49999), said('50000', 52000)], [{ words: '96% of 50,000', share: 96 }, { words: '99% of 50,000', share: 99 }, { words: '104% of 50,000', share: 100 }])
  assert.deepEqual([said('1', 0.29).words, said('4.50', 0).words, said('10', -5)], ['29% of 1', '0% of 4.50', { words: '-50% of 10', share: 0 }])
  assert.deepEqual(said('50000', 52000, { less: true }), { words: '104% of at most 50,000', share: null })
  assert.deepEqual([50000, 50400, 49600].map((value) => said('50000', value, { less: true }).words), ['100% of at most 50,000', '101% of at most 50,000', '100% of at most 50,000'], 'too much never reads as just enough')
  assert.deepEqual([drawNumber({ goal: '5' }, { value: 1 }, true).goal, drawNumber({}, { value: 1 }).goal], [null, null])
})

test('under a number stands the time it is about, and what is counted only where the tile has no title', () => {
  const measure = { field: null, label: 'How many' }
  const under = (tile, time) => NumberTile.setup({ tile, said: { value: 1, measure, time, compared: null } }, context).under.value
  assert.deepEqual([under({ title: 'Sold' }, 'month'), under({}, 'month'), under({}, ''), under({ title: 'Sold' }, '')], ['This month', 'How many, This month', 'How many', ''])
})

// ---- a tile and the page ----

test('the list behind a tile is of the records that it counted', async () => {
  const tile = tileOf({ fbuyer: 'buyer_id', fwhen: 'day' }, { title: 'Sold', rules: [['state', '=', 'sale']] })
  const { picked } = partFor(tile, ALL, onlyChosen({ fbuyer: [14], fwhen: 'last_month' }))
  const asked = []
  await readTile(async (_, { domain }) => {
    asked.push(domain)
    return { groups: [[1]] }
  }, tile, ORDERS, TODAY, picked)
  state.menus = [{ id: 10, name: 'Sales', action: { model: 'ir.actions.act_window', id: 7, res_model: 'sale.order' }, children: [] }]
  const address = addressOf(state.menus, tile, questionOf(tile, ORDERS, TODAY, picked).domain, 'Sold')
  assert.deepEqual(JSON.parse(new URLSearchParams(address.split('?')[1]).get('d')), asked[0])
  const beginsWith = (...what) => new URLSearchParams(addressOf(state.menus, tile, ...what).split('?')[1]).get('f')
  assert.deepEqual([beginsWith(asked[0], 'Sold'), beginsWith([], 'Sold'), beginsWith([], 'Sold', 5)], ['-', '-', null], 'the filters that entry begins with are off, as the tile knows nothing of them')
})

test('the page reads its address, follows it back, and lets go of it on the way to another page', async () => {
  const listeners = {}
  const own = '#/s/studio.dashboard.3?m=9'
  const before = { window: globalThis.window, location: globalThis.location, fetch: globalThis.fetch }
  const said = { name: 'Sales', items: [{ ...tileOf({ fwhen: 'day' }), row: 1, col: 1 }], filters: [{ id: 'fwhen', kind: 'date', start: 'month' }] }
  Object.assign(globalThis, {
    location: { hash: `${own}&fwhen=last_month` },
    window: { addEventListener: (name, work) => (listeners[name] = work), removeEventListener() {} },
    fetch: async () => new globalThis.Response(JSON.stringify(said), { status: 200, headers: { 'Content-Type': 'application/json' } }),
  })
  try {
    const { setup } = await loadComponent(new URL('../../apps/studio/editor/src/dashboards/DashboardPage.vue', import.meta.url), { vue: mounted, './today.js': stillClock })
    const page = setup({ dashboard: 3 }, context)
    await page.read()
    const now = () => page.chosen.value.fwhen
    assert.deepEqual([page.page.problem, now(), page.filters.value[0].name], ['', 'last_month', 'Day'])
    page.choose({ id: 'fwhen', value: 'today' })
    assert.deepEqual([globalThis.location.hash, now()], [`${own}&fwhen=today`, 'last_month'], 'what stands in the address counts, once it does')
    listeners.hashchange()
    assert.equal(now(), 'today')
    page.clear()
    assert.equal(globalThis.location.hash, own)
    globalThis.location.hash = `${own}&fwhen=last_month` // the browser's Back
    listeners.hashchange()
    assert.equal(now(), 'last_month')
    globalThis.location.hash = '#/a/7'
    listeners.hashchange()
    assert.equal(now(), 'last_month', 'another page says nothing of this one')
  } finally {
    Object.assign(globalThis, before)
  }
})

test('a tile asks again only when something is chosen that it follows', async () => {
  const before = { window: globalThis.window, asked: globalThis.asked }
  Object.assign(globalThis, { window: {}, asked: [] })
  const live = moduleOf(`export const useLive = () => ({ state: {}, begin() {}, overtake() {}, follow() {}, ask: async (model, action, body) => {
    globalThis.asked.push(JSON.stringify(body.domain))
    return { groups: [[1]] }
  } })`)
  try {
    const { setup } = await loadComponent(new URL('../../apps/studio/editor/src/dashboards/DashboardTile.vue', import.meta.url), { vue: mounted, '@client/server/live.js': live })
    const tile = tileOf({ fbuyer: 'buyer_id' })
    const props = shallowReactive({ tile, today: TODAY, menus: [], picked: [], aside: [] })
    setup(props, context)
    const choose = async (query) => {
      Object.assign(props, partFor(tile, ALL, chosenFrom(query, ALL)))
      await settlePromises(20)
      return globalThis.asked.length
    }
    assert.equal(await choose(''), 1)
    assert.equal(await choose('fword=desk'), 1, 'it does not follow the word')
    assert.equal(await choose('fword=desk&fbuyer=14'), 2)
    assert.match(globalThis.asked[1], /"buyer_id","in",\[14\]/u)
    assert.equal(await choose('fbuyer=14'), 2)
  } finally {
    Object.assign(globalThis, before)
  }
})

test('the row says once something differs from its start, moves a time, and tells a screen reader how many follow', async () => {
  const filters = [{ ...WHEN, start: 'month' }, STATE]
  const props = shallowReactive({ filters, chosen: chosenFrom('', filters), items: [tileOf({ fwhen: 'day' }), tileOf({}), { type: 'words' }], today: TODAY })
  const said = []
  const row = DashboardFilters.setup(props, { emit: (...what) => said.push(what), expose() {} })
  assert.deepEqual([row.isChanged.value, row.isMoved(filters[0]), row.isMoved(STATE)], [false, true, false])
  row.move(filters[0], -1)
  assert.deepEqual(said, [['choose', { id: 'fwhen', value: 'last_month' }]])
  props.chosen = { ...props.chosen, fwhen: 'last_month' }
  await nextTick()
  assert.deepEqual([row.isChanged.value, row.news.value], [true, 'When: Last month. 1 of 2 tiles follow.'])
})

test('in the window each choice counts at once, no more than twenty, and days only once both are there', () => {
  const open = (filter, value) => {
    const said = []
    return { said, window: FilterWindow.setup({ filter, value }, { emit: (...what) => said.push(what), expose() {} }) }
  }
  const days = open(WHEN, 'month')
  days.window.setDay(0, '2026-02-01')
  assert.deepEqual([days.said, days.window.isWrong.value], [[], false])
  days.window.setDay(1, '2026-01-01')
  assert.deepEqual([days.said, days.window.isWrong.value], [[], true])
  days.window.setDay(1, '2026-02-03')
  assert.deepEqual([days.said, days.window.isWrong.value], [[['choose', '2026-02-01~2026-02-03']], false])
  const few = open(STATE, ['sale'])
  few.window.tick('a,b%')
  few.window.tick('sale')
  assert.deepEqual(few.said, [['choose', ['sale', 'a,b%']], ['choose', []]])
  const many = open(BUYER, Array.from({ length: 20 }, (_, at) => at + 1))
  many.window.setRecords([...many.window.records.value, 21])
  assert.deepEqual([many.window.isFull.value, many.said[0][1].length], [true, 20])
  const mine = open(SELLER, ['me'])
  assert.deepEqual(mine.window.records.value, [], 'whoever is looking is no record to take off')
  const word = open(WORD, '')
  word.window.setWord()
  word.window.word.value = ' oak '
  word.window.setWord()
  assert.deepEqual(word.said, [['choose', 'oak']])
  word.window.setWord() // the box loses the keys after Enter, before what was chosen has come back
  assert.equal(word.said.length, 1, 'a word is said once')
  word.window.word.value = ''
  word.window.setWord()
  assert.deepEqual(word.said[1], ['choose', ''])
})
