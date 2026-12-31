// Unit tests of the cards a phone shows records as: which columns of a view a card shows and where, how high it is, and what a
// drawn card, its groups and its totals say; and of the agenda, whose events stand under their days.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h } from 'vue'

import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { cardFields, cardLines, dayAttrs, MOST_FACTS } = await import('../src/lists/card-fields.js')
const { device } = await import('../src/shared/device.js')
const { state } = await import('../src/shared/store.js')
const { saysNothing } = await import('../src/shared/format.js')
const { agendaAt, daysOver } = await import('../src/calendar/agenda.js')
const { agendaOf, DAY, HOUR } = await import('../src/calendar/timeline.js')

const column = (name, type = 'char', attrs = {}, more = {}) => ({ name, label: name, field: { name, type, ...more }, node: { attrs }, sum: attrs.sum })
const names = (card) => ({
  title: card.title && card.title.name,
  picture: card.picture && card.picture.name,
  amount: card.amount && card.amount.name,
  day: card.day && card.day.name,
  state: card.state && card.state.name,
  facts: card.facts.map((one) => one.column.name),
})
const RecordCard = await partOf('../src/lists/RecordCard.vue')
const CardTotals = await partOf('../src/lists/CardTotals.vue')

const FieldValue = { props: ['field', 'attrs', 'value', 'record'], render() {
  return h('i', String(this.value && this.value.name ? this.value.name : this.value))
} }

function draw(component, props) {
  const app = createApp({ render: () => h(component, props) })
  app.config.globalProperties.t = (text, ...values) => text.replace(/\{(\d+)\}/gu, (whole, at) => values[at])
  app.component('FieldValue', FieldValue)
  app.component('RecordCard', RecordCard)
  app.component('CardTotals', CardTotals)
  const wrong = watchDrawing(app)
  const place = {}
  app.mount(place)
  assert.deepEqual(wrong(), [])
  return { app, text: () => textOf({ children: place.children }).replace(/\s+/gu, ' ').trim() }
}

test('a view of no columns gives a card with nothing on it, one of the name alone a card with the name alone', () => {
  assert.deepEqual(names(cardFields([])), { title: null, picture: null, amount: null, day: null, state: null, facts: [] })
  assert.equal(draw(RecordCard, { card: cardFields([]), record: { id: 1 } }).text(), '')
  assert.equal(cardLines(cardFields([])), 1)
  const alone = cardFields([column('name')])
  assert.deepEqual(names(alone), { title: 'name', picture: null, amount: null, day: null, state: null, facts: [] })
  assert.equal(cardLines(alone), 1)
  const picture = cardFields([column('photo', 'binary', { widget: 'image' })])
  assert.deepEqual(names(picture), { title: null, picture: 'photo', amount: null, day: null, state: null, facts: [] })
})

test('the name is found wherever it stands; without one it is the first required words, any words, the first column', () => {
  assert.equal(cardFields([column('code'), column('name')]).title.name, 'name')
  assert.equal(cardFields([column('code'), column('display_name')]).title.name, 'display_name')
  assert.equal(cardFields([column('count', 'integer'), column('note'), column('partner_id', 'many2one', {}, { required: true })]).title.name, 'partner_id')
  assert.equal(cardFields([column('count', 'integer', {}, { required: true }), column('note')]).title.name, 'note')
  assert.equal(cardFields([column('count', 'integer'), column('day', 'date')]).title.name, 'count')
})

test('an amount, the one day and the state stand at the right, a picture at the left, and three facts at the most below the name', () => {
  const card = cardFields([
    column('sequence', 'integer', { widget: 'handle' }),
    column('photo', 'binary', { widget: 'image' }),
    column('name'),
    column('partner_id', 'many2one'),
    column('due', 'date'),
    column('total', 'monetary', { sum: 'Total' }),
    column('state', 'selection', { widget: 'badge' }),
    column('note', 'text'),
    column('code'),
    column('email'),
    column('phone'),
  ])
  assert.deepEqual(names(card), { title: 'name', picture: 'photo', amount: 'total', day: 'due', state: 'state', facts: ['partner_id', 'code', 'email'] })
  assert.equal(card.facts.length, MOST_FACTS)
  assert.equal(cardLines(card), 4)
  // many lines of text come after short values, and what a table hides at first comes last
  const long = cardFields([column('name'), column('note', 'text'), column('city', 'char', { optional: 'hide' }), column('code')])
  assert.deepEqual(names(long).facts, ['code', 'note', 'city'])
  // more at the right than below the name: the right side says how high it is
  assert.equal(cardLines(cardFields([column('name'), column('total', 'monetary'), column('due', 'date'), column('state', 'selection')])), 3)
})

test('of several days none stands alone at the right, a column of the state is one by its colours, and a priority is no state', () => {
  assert.deepEqual(names(cardFields([column('name'), column('start', 'date'), column('stop', 'datetime')])), { title: 'name', picture: null, amount: null, day: null, state: null, facts: ['start', 'stop'] })
  assert.equal(cardFields([column('name'), column('kind', 'selection'), column('stage_id', 'many2one', { 'decoration-success': 'done' })]).state.name, 'stage_id')
  const agreement = cardFields([column('name'), column('date_end', 'date', { 'decoration-danger': 'late' }), column('state', 'selection', { widget: 'badge' })])
  assert.deepEqual([agreement.day.name, agreement.state.name], ['date_end', 'state'], 'a day that turns red is no state where a badge is one')
  const card = cardFields([column('name'), column('priority', 'selection', { widget: 'priority' })])
  assert.equal(card.state, null)
  assert.deepEqual(names(card).facts, ['priority'])
})

test('a value that does not say what it is has its label; money, words that speak, a single link and people do not', () => {
  const labels = (...columns) => Object.fromEntries(cardFields([column('name'), ...columns]).facts.map((one) => [one.column.name, one.label]))
  assert.deepEqual(labels(column('count', 'integer'), column('partner_id', 'many2one'), column('email')), { count: 'count', partner_id: '', email: '' })
  assert.deepEqual(labels(column('partner_id', 'many2one'), column('team_id', 'many2one'), column('user_id', 'many2one', { widget: 'many2one_avatar_user' })), { partner_id: 'partner_id', team_id: 'team_id', user_id: '' })
  assert.deepEqual(labels(column('tag_ids', 'many2many'), column('site', 'char', { widget: 'url' }), column('active', 'boolean')), { tag_ids: '', site: '', active: 'active' })
  assert.equal(cardFields([column('name'), column('total', 'monetary')]).amountLabel, '')
  assert.equal(cardFields([column('name'), column('total', 'float', { widget: 'monetary' })]).amountLabel, '')
  assert.equal(cardFields([column('name'), column('hours', 'float', { sum: 'Total' })]).amountLabel, 'hours')
  assert.equal(cardFields([column('name'), column('hours', 'float')]).amount, null, 'a number without a sum is one fact among others')
})

test('an empty value takes no line, zero does, and a moment on a card is its day unless the view asks for more', () => {
  for (const empty of [null, undefined, '', false, []]) {
    assert.equal(saysNothing(empty), true, JSON.stringify(empty))
  }
  for (const value of [0, 'a', true, [1], { id: 1 }]) {
    assert.equal(saysNothing(value), false, JSON.stringify(value))
  }
  assert.deepEqual(dayAttrs(column('at', 'datetime', { string: 'At' })), { string: 'At', precision: 'day' })
  assert.deepEqual(dayAttrs(column('at', 'datetime', { precision: 'minute' })), { precision: 'minute' })
  assert.deepEqual(dayAttrs(column('at', 'date')), {})
})

test('a drawn card says the values of its record, leaves empty ones out and shows a tick only while records are picked', () => {
  const long = 'The Royal Society for the Preservation of Historic Lighthouses and Coastal Signals '.repeat(4).trim()
  const card = cardFields([column('name'), column('partner_id', 'many2one'), column('count', 'integer'), column('late', 'boolean'), column('total', 'float', { sum: 'Total' }), column('state', 'selection', { widget: 'badge' }, { selection: [{ value: 'draft', label: 'Draft' }] })])
  const record = { id: 1, name: long, partner_id: null, count: 0, late: true, total: 12, state: 'draft' }
  assert.equal(draw(RecordCard, { card, record }).text(), `${long} count 0 late ✓ total 12 Draft`)
  assert.equal(draw(RecordCard, { card, record: { ...record, late: false, state: null }, picking: true }).text(), `✓ ${long} count 0 total 12`)
  assert.equal(draw(RecordCard, { card, record: { ...record, name: 'Short' }, ticks: true }).text().slice(0, 7), '✓ Short', 'a mouse picks by the tick, so it is there all along')
})

test('an amount that stands as the state of a card is written as any other amount', () => {
  state.currencies = { 'res.currency': { 3: { sign: '¥', after: false, digits: 0 } } }
  const card = cardFields([column('name'), column('total', 'monetary', { 'decoration-danger': 'total < 0' }, { currency_field: 'coin' })])
  assert.equal(names(card).state, 'total')
  assert.match(draw(RecordCard, { card, record: { id: 1, name: 'A', total: 1500, coin: 3 } }).text(), /¥\s1,500$/u)
  state.currencies = {}
})

test('a person on a card has their name beside the face, and several are faces alone', () => {
  const card = cardFields([column('name'), column('user_ids', 'many2many', { widget: 'many2many_avatar_user' }, { model: 'res.users' }), column('user_id', 'many2one', { widget: 'many2one_avatar_user' })])
  state.names = { 'res.users': { 7: 'Ada' } }
  assert.equal(draw(RecordCard, { card, record: { id: 1, name: 'A', user_ids: [7], user_id: { id: 2, name: 'Bo' } } }).text(), 'A 7 Ada Bo Bo')
  assert.equal(draw(RecordCard, { card, record: { id: 1, name: 'A', user_ids: [7, 8], user_id: null } }).text(), 'A 7,8')
})

test('a list of cards draws groups with their count and sum, lines on their way, records that are gone, and the totals', async () => {
  const ListCards = await partOf('../src/lists/ListCards.vue')
  const columns = [column('name'), column('total', 'integer', { sum: 'Total' }, {})]
  const props = { card: cardFields(columns), columns, above: 0, below: 0, selected: new Set(), lit: new Set(), picks: true, picking: false, sums: { total: 7 } }
  const rows = [
    { kind: 'group', key: 'g', part: { stretch: { total: 200 }, group: { label: 'Ada', count: 200, sums: { total: 5 } } } },
    { kind: 'record', key: 1, record: { id: 1, name: 'First', total: 5 } },
    { kind: 'record', key: 2, record: null },
    { kind: 'record', key: 3, record: { id: 3, gone: true } },
    { kind: 'more', key: 'm', part: { stretch: { total: 200 } } },
  ]
  device.touch = true
  const text = draw(ListCards, { ...props, rows }).text()
  assert.match(text, /^› Ada 200 Total 5 First total 5 This record is no longer here\. the first [\d,]+ of 200 total Total 7$/u)
  assert.equal(draw(ListCards, { ...props, rows: [], sums: {} }).text(), '')
  device.touch = false
  assert.match(draw(ListCards, { ...props, rows }).text(), / ✓ First /u, 'without touch no finger can hold a card: it has a tick')
  assert.doesNotMatch(draw(ListCards, { ...props, rows, picks: false }).text(), /✓/u, 'none where nothing can be picked')
})

test('an agenda opens at today: the days that are over wait behind a button, unless nothing is still to come', () => {
  const days = [1, 3, 5].map((day) => ({ day: day * DAY }))
  assert.deepEqual([0, 1, 2, 3, 4, 5, 6].map((today) => daysOver(days, today * DAY, 0)), [0, 0, 1, 1, 2, 2, 0])
  assert.equal(daysOver(days, 3 * DAY, 4 * DAY), 0, 'a month to come begins with its first record, also one that started before')
  assert.equal(daysOver([], 3 * DAY, 0), 0)
})

test('what began on an earlier day and still goes on stands first under today, with when it ends; what is over does not', () => {
  const day = Date.UTC(2026, 11, 23)
  const month = { start: day - (22 * DAY), stop: day + (9 * DAY) }
  const event = (id, start, stop, whole = false) => ({ id, start: day + start, stop: day + stop, whole, record: {} })
  const events = [
    event(1, -2 * DAY, (5 * DAY) + HOUR), event(2, -3 * DAY, 2 * DAY, true), event(3, -DAY, 15 * HOUR), event(4, -DAY, DAY, true), // still going on
    event(5, -2 * DAY, 0, true), event(6, -DAY, -HOUR), event(7, -DAY, 0), event(8, -HOUR, -HOUR), // over by last midnight
    event(9, 8 * HOUR, 9 * HOUR), event(11, 0, HOUR), event(10, DAY, 3 * DAY, true),
  ]
  const [before, now, after] = [(one) => one.day < day, (one) => one.day === day, (one) => one.day > day].map((which) => agendaAt(events, day, month).filter(which).flatMap((one) => one.events.map((held) => [held.event.id, held.when])))
  assert.deepEqual(before.map(([id]) => id).sort(), [5, 6, 7, 8])
  assert.deepEqual(now, [[1, 'until 12/28/2026'], [2, 'until 12/24/2026'], [3, 'until 03:00 PM'], [4, 'All day'], [11, '12:00 AM – 01:00 AM'], [9, '08:00 AM – 09:00 AM']])
  assert.deepEqual(after.map(([id]) => id), [10])
  assert.equal(daysOver(agendaAt(events, day, month), day, month.start), 2)
  const under = (window) => agendaAt([event(1, -2 * DAY, 5 * DAY)], day, window).map((one) => (one.day - day) / DAY)
  assert.deepEqual([under({ start: day, stop: day + DAY }), under({ start: day - DAY, stop: day }), under({ start: day + DAY, stop: day + (2 * DAY) })], [[0], [-2], [-2]], 'only where today is shown')
})

test('the agenda puts events under the day they begin on, the soonest first, and says when each is or ends', () => {
  const day = Date.UTC(2026, 11, 8)
  const [late, early, over, whole, days, moment] = [
    { id: 1, start: day + (15 * HOUR), stop: day + (16 * HOUR) },
    { id: 2, start: day + (9 * HOUR), stop: day + (10 * HOUR) },
    { id: 3, start: day + (10 * HOUR), stop: day + DAY + (11 * HOUR) },
    { id: 4, start: day + DAY, stop: day + (2 * DAY), whole: true },
    { id: 5, start: day + DAY, stop: day + (3 * DAY), whole: true },
    { id: 6, start: day + (20 * HOUR), stop: day + (20 * HOUR) },
  ]
  assert.deepEqual(agendaOf([]), [])
  const agenda = agendaOf([whole, late, early, over, days, moment])
  assert.deepEqual(agenda.map((one) => one.day), [day, day + DAY])
  assert.equal(agenda[0].label, 'Tuesday, December 8')
  assert.deepEqual(agenda.map((one) => one.events.map(({ event }) => event.id)), [[2, 3, 1, 6], [4, 5]])
  const whens = agenda.flatMap((one) => one.events.map(({ when }) => when))
  assert.match(whens[0], /9:00.* – .*10:00/u)
  assert.match(whens[1], /10:00.*, until .*11:00/u)
  assert.doesNotMatch(whens[3], /–/u)
  assert.equal(whens[4], 'All day')
  assert.match(whens[5], /^until /u)
})
