// Unit tests of the search field: what it offers for a model by itself, what typed words can stand for, the filters by a
// date, and what all of it asks the server.
import assert from 'node:assert/strict'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { offersOf, readDay, readNumber, readWords, shownWord, suggestionsFor, wordGroups } = await import('../src/search/offers.js')
const { dateDomain, dateOptions, dateSpans, dateWords, pressDate, reachOf, startDates } = await import('../src/search/dates.js')
const { dated, relativeMoment } = await import('../src/shared/domain.js')
const { formatGroup } = await import('../src/shared/words.js')
const { setFormats } = await import('../src/server/moments.js')
const { parseXml } = await import('../src/views/xml.js')

const field = (name, type, more = {}) => [name, { name, type, label: name[0].toUpperCase() + name.slice(1), searchable: true, sortable: true, ...more }]
const fields = Object.fromEntries([
  field('name', 'char'),
  field('email', 'char'),
  field('who', 'many2one', { model: 't.partner' }),
  field('state', 'selection', { selection: [{ value: 'draft', label: 'Draft' }, { value: 'done', label: 'Done' }] }),
  field('day', 'date'),
  field('at', 'datetime'),
  field('late', 'boolean'),
  field('amount', 'float'),
  field('size', 'integer'),
  field('active', 'boolean'),
  field('create_date', 'datetime'),
  field('worked', 'float', { searchable: false, sortable: false }),
  field('company_id', 'many2one', { model: 'res.company' }),
])
const list = parseXml('<list><field name="name"/><field name="who"/><field name="state"/><field name="day"/><field name="worked"/><field name="company_id"/><field name="amount"/></list>')
const search = (inside) => parseXml(`<search>${inside}</search>`)
const labels = (ones) => ones.map((one) => `${one.label}: ${one.shown}`)

test('a model without a search view is searched, filtered and grouped by what its list shows', () => {
  const parts = offersOf({ fields, list, search: null })
  assert.deepEqual(parts.textFields, ['name'])
  assert.deepEqual(parts.fields.map((one) => one.name), ['name', 'who', 'state', 'day', 'amount']) // nothing that cannot be searched, no company
  assert.deepEqual(parts.dates.map((one) => one.field), ['day', 'create_date'])
  assert.deepEqual(parts.groups.map((one) => [one.name, one.by]), [['field:who', ''], ['field:state', ''], ['field:day', 'month']])
  assert.deepEqual(parts.filters.map((one) => one.domain), [[['active', '=', false]]])
  const undated = parseXml('<list><field name="name"/></list>')
  const changed = Object.fromEntries([field('write_date', 'datetime'), ...Object.entries(fields).reverse()])
  assert.deepEqual(offersOf({ fields: changed, list: undated, search: null }).dates.map((one) => one.field), ['at', 'day', 'create_date']) // no date shown: those there are
  const { active, ...without } = fields
  assert.equal(active.type, 'boolean')
  assert.deepEqual(offersOf({ fields: without, list, search: null }).filters, [])
})

test('a view that names a link first is searched by that link\'s name, and by the record\'s own name where the view names no text', () => {
  assert.deepEqual(offersOf({ fields, list, search: search('<field name="who"/>') }).textFields, ['who', 'name'])
  assert.deepEqual(offersOf({ fields, list, search: search('<field name="who"/><field name="email"/>') }).textFields, ['who', 'email'])
})

test('what the search view says comes first, and what it says itself is not said again', () => {
  const view = search(`<field name="email"/><field name="who" string="Buyer" operator="child_of"/><filter name="gone" string="Put away" domain="[('active', '=', False)]" domain-json='[["active","=",false]]'/>
    <filter name="when" date="at" string="Moment" start_month="-1" end_month="1"/><filter name="bad" date="state"/>
    <filter name="by_state" string="State" context="{'group_by': 'state'}" context-json='{"group_by": "state"}'/>
    <filter name="by_company" context="{'group_by': 'company_id'}" context-json='{"group_by": "company_id"}'/>`)
  const parts = offersOf({ fields, list, search: view })
  assert.deepEqual(parts.fields.slice(0, 2).map((one) => [one.label, one.operator]), [['Email', ''], ['Buyer', 'child_of']])
  assert.deepEqual(parts.filters.map((one) => one.name), ['gone'])
  assert.deepEqual(parts.dates.map((one) => [one.name, one.field, one.label]), [['when', 'at', 'Moment']])
  assert.deepEqual(parts.groups.map((one) => one.name), ['by_state'])
})

test('typed words are offered for each field that can hold them, all texts at once first', () => {
  const parts = offersOf({ fields, list, search: search('<field name="name"/><field name="email"/>') })
  assert.deepEqual(labels(suggestionsFor(parts, ' do ')), ['Name or Email: do', 'Name: do', 'Email: do', 'Who: do', 'State: Done'])
  assert.deepEqual(labels(suggestionsFor(parts, '12')).filter((one) => one.startsWith('Amount')), ['Amount: 12'])
  assert.deepEqual(labels(suggestionsFor(parts, '2026-02-03')).filter((one) => one.startsWith('Day')).length, 1)
  assert.deepEqual(suggestionsFor(parts, '   '), [])
  assert.equal(suggestionsFor(parts, 'x').find((one) => one.word.f === 'who').model, 't.partner')
  assert.equal(suggestionsFor(offersOf({ fields, list, search: null }), 'x')[0].word.f, 'name') // the one text field first
})

test('numbers and days as the person writes them, and nothing else for one', () => {
  setFormats({ date_format: 'dmy', number_format: 'dot_comma' })
  assert.equal(readNumber('1.234,5'), 1234.5)
  assert.equal(readDay('3.2.26'), '2026-02-03')
  setFormats({})
  assert.equal(readNumber('1,234.5'), 1234.5)
  assert.equal(readNumber('-3'), -3)
  for (const text of ['', 'x', '1x', '--1', '1e999', '.']) {
    assert.equal(readNumber(text), null, text)
  }
  assert.equal(readDay('2026-02-28'), '2026-02-28')
  assert.equal(readDay('3/2/2026'), '2026-03-02')
  for (const text of ['2026-02-29', '2026-13-01', 'x', '1/2', '0000-01-01']) {
    assert.equal(readDay(text), null, text)
  }
})

test('words of one field are joined by or, of several by and, and what an address cannot mean is dropped', () => {
  const parts = offersOf({ fields, list, search: search('<field name="name"/><field name="email"/><field name="size" filter_domain="[(\'size\', \'&gt;=\', self)]"/>') })
  const said = [{ f: '', v: 'x' }, { f: 'who', v: 'ada' }, { f: 'who', id: 7, l: 'Bob' }, { f: 'size', v: 4 }, { f: 'state', v: 'done' }]
  const groups = wordGroups(readWords(JSON.stringify(said), parts, fields), parts, fields, {})
  assert.deepEqual(groups.map((one) => one.domain), [
    ['|', ['name', 'ilike', 'x'], ['email', 'ilike', 'x']],
    ['|', ['who', 'ilike', 'ada'], ['who', 'in', [7]]],
    [['size', '>=', 4]],
    [['state', '=', 'done']],
  ])
  assert.deepEqual(groups.map((one) => one.label), ['Name or Email', 'Who', 'Size', 'State'])
  const nameOf = (model, id) => `${model} ${id}`
  assert.deepEqual([said[2], { f: 'who', id: 7 }, said[4], { f: 'late', v: false }].map((one) => shownWord(one, fields, nameOf)), ['Bob', 't.partner 7', 'Done', 'No'])
  for (const text of ['x', '{}', '[1]', '[null]', '[{"f":"gone","v":1}]', '[{"f":"worked","v":1}]', '[{"f":"toString","v":1}]', '[{"f":"who","id":"7"}]', '[{"f":"name","id":7}]', '[{"f":"name","v":["a"]}]']) {
    assert.deepEqual(readWords(text, parts, fields), [], text)
  }
})

test('a day looked for in a moment is that whole day on the person\'s clock', () => {
  const parts = offersOf({ fields, list, search: search('<field name="at"/>') })
  setFormats({ tz: 'America/New_York' })
  assert.deepEqual(wordGroups([{ f: 'at', v: '2026-03-08' }], parts, fields, {})[0].domain, ['&', ['at', '>=', '2026-03-08 05:00:00'], ['at', '<', '2026-03-09 04:00:00']]) // the day the clocks go forward
  setFormats({})
})

// ---- filters by a date ------------------------------------------------------------------------

const at = (day) => Date.parse(`${day}T12:00:00Z`)
const between = (domain, now) => dated(domain, fields, now).filter(Array.isArray).map((one) => one[2])

test('a month, a quarter and a year, across the turn of a year', () => {
  const now = at('2026-01-31')
  assert.deepEqual(between(dateDomain('day', ['month', 'year'], '', now), now), ['2026-01-01', '2026-02-01'])
  assert.deepEqual(pressDate([], 'month-1', now), ['month-1', 'year-1']) // December was last year
  assert.deepEqual(between(dateDomain('day', ['month-1', 'year-1'], '', now), now), ['2025-12-01', '2026-01-01'])
  assert.deepEqual(between(dateDomain('day', ['fourth_quarter', 'year-1'], '', now), now), ['2025-10-01', '2026-01-01'])
  assert.deepEqual(between(dateDomain('day', ['year', 'year-1'], '', now), now), ['2026-01-01', '2027-01-01', '2025-01-01', '2026-01-01'])
  assert.equal(dateWords(['month-1', 'year-1'], '', now), 'December 2025')
  assert.equal(dateWords(['first_quarter', 'year'], '', now), 'Q1 2026')
  assert.equal(dateWords(['year', 'year-1'], '', now), '2025 or 2026')
  assert.deepEqual(dateDomain('day', ['odd', 'month-99', '']), [])
})

test('a month of each year ticked, and taking the last year away takes all away', () => {
  const now = at('2026-05-10')
  const both = pressDate(pressDate([], 'month', now), 'year-1', now)
  assert.deepEqual(both, ['month', 'year', 'year-1'])
  assert.equal(dateWords(both, '', now), 'May 2025 or May 2026')
  assert.deepEqual(pressDate(both, 'year', now), ['month', 'year-1'])
  assert.deepEqual(pressDate(['month', 'year'], 'year', now), [])
  assert.deepEqual(pressDate(['year'], 'odd', now), ['year'])
})

test('the time before, and the same time a year earlier', () => {
  const now = at('2026-01-15')
  assert.equal(dateWords(['month', 'year'], 'previous', now), 'December 2025')
  assert.equal(dateWords(['month', 'year'], 'year', now), 'January 2025')
  assert.equal(dateWords(['first_quarter', 'year'], 'previous', now), 'Q4 2025')
  assert.equal(dateWords(['year'], 'previous', now), '2025')
  assert.equal(dateWords(['year', 'year-1'], 'previous', now), '2023 or 2024')
  assert.deepEqual(between(dateDomain('day', ['month', 'year'], 'previous', now), now), ['2025-12-01', '2026-01-01'])
  const [span] = dateSpans(['month', 'year'], 'previous', now)
  assert.deepEqual([new Date(span.start).toISOString().slice(0, 10), new Date(span.stop).toISOString().slice(0, 10)], ['2025-12-01', '2026-01-01'])
})

test('which months and years a view offers, and what it starts with', () => {
  const now = at('2026-01-15')
  const names = dateOptions(reachOf({}), now).map((ones) => ones.map((one) => one.label))
  assert.deepEqual(names, [['January', 'December', 'November'], ['Q1', 'Q2', 'Q3', 'Q4'], ['2026', '2025', '2024']])
  assert.deepEqual(dateOptions(reachOf({ start_month: '0', end_month: '1', start_year: '0', end_year: '0' }), now).map((ones) => ones.map((one) => one.name)), [['month+1', 'month'], ['first_quarter', 'second_quarter', 'third_quarter', 'fourth_quarter'], ['year']])
  assert.deepEqual(reachOf({ start_month: '-900', end_month: 'x' }).months, [-24, 0])
  assert.deepEqual(startDates('month-1,odd', '', now), ['month-1', 'year-1'])
  assert.deepEqual(startDates(1, 'year', now), ['year'])
  assert.deepEqual(startDates(1, '', now), ['month', 'year'])
})

test('a month back from the end of a long month is the last day of the short one', () => {
  assert.equal(relativeMoment('today -1m', 'date', at('2026-03-31')), '2026-02-28')
  assert.equal(relativeMoment('today -1y', 'date', at('2028-02-29')), '2027-02-28')
  assert.equal(relativeMoment('today =1d -1m', 'date', at('2026-03-31')), '2026-02-01')
  assert.equal(relativeMoment('today =monday', 'date', at('2026-03-01')), '2026-02-23') // a Sunday belongs to the week before
  assert.equal(relativeMoment('today =monday', 'date', at('2026-03-02')), '2026-03-02')
  assert.equal(relativeMoment('today =friday', 'date', at('2026-03-02')), null)
})

test('a week over the turn of a year is called by the year it is counted in', () => {
  assert.equal(formatGroup('2024-12-30', { type: 'date' }, 'week'), 'W1 2025')
  assert.equal(formatGroup('2020-12-28', { type: 'date' }, 'week'), 'W53 2020')
  assert.equal(formatGroup('2026-06-01', { type: 'date' }, 'week'), 'W23 2026')
})
