// Unit tests of two times beside each other in a chart and a pivot table (compared.js): which bars stand side by side, what
// each of them opens, and by how much one differs from the other.
import assert from 'node:assert/strict'
import { test } from 'node:test'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
const { changeOf, drawnCompared, partsWithin, readComparedChart, readComparedPivot, showChange } = await import('../src/charts/compared.js')
const { COUNT, dimensionFrom, measuresOf } = await import('../src/charts/measures.js')
const { setFormats } = await import('../src/server/moments.js')
setFormats({ tz: 'UTC' })

const fields = Object.fromEntries([['day', 'date'], ['at', 'datetime'], ['who', 'char'], ['amount', 'float']].map(([name, type]) => [name, { name, type, label: name, searchable: true, sortable: true }]))
const records = [['2026-01-10', 'ada', 1], ['2026-01-20', 'bob', 2], ['2026-03-05', 'ada', 4], ['2025-10-10', 'ada', 8], ['2025-12-31', 'cid', 16], ['2024-01-01', 'ada', 32]].map(([day, who, amount]) => ({ day, who, amount }))

// What the server answers to read_group.
const month = (day) => `${day.slice(0, 7)}-01`
function meets(record, domain) {
  const done = []
  for (const item of [...domain].reverse()) {
    if (item === '&' || item === '|') {
      const [one, other] = [done.pop(), done.pop()]
      done.push(item === '|' ? one || other : one && other)
    } else {
      const [name, sign, value] = item
      done.push({ '=': record[name] === value, '>=': record[name] >= value, '<': record[name] < value, in: Array.isArray(value) && value.includes(record[name]) }[sign])
    }
  }
  return done.every(Boolean)
}
const ask = async ({ domain, groupby, aggregates }) => {
  const groups = new Map()
  for (const record of records.filter((one) => meets(one, domain))) {
    const key = groupby.map((spec) => (spec === 'day:month' ? month(record.day) : record[spec]))
    const row = groups.get(JSON.stringify(key)) || [...key, ...aggregates.map(() => 0)]
    aggregates.forEach((one, at) => (row[key.length + at] += one === COUNT ? 1 : record.amount))
    groups.set(JSON.stringify(key), row)
  }
  const none = groupby.length || groups.size ? [] : [aggregates.map(() => 0)]
  return { groups: [...groups.values(), ...none].sort((one, other) => (one[0] < other[0] ? -1 : 1)) }
}
const time = (label, from, to) => ({ label, domain: [['day', '>=', from], ['day', '<', to]], spans: [{ start: Date.parse(from), stop: Date.parse(to), unit: 'quarter' }] })
const compared = { field: 'day', now: time('Q1 2026', '2026-01-01', '2026-04-01'), then: time('Q4 2025', '2025-10-01', '2026-01-01') }
const amount = measuresOf(fields).find((one) => one.name === 'amount')
const chartBy = (text, order = '') => ({ x: text ? dimensionFrom(text, fields) : null, by: null, measure: amount, order })
const totalOf = (domain) => records.filter((one) => meets(one, domain)).reduce((sum, one) => sum + one.amount, 0)

test('compared: the first month stands beside the first, months with nothing in them too, and each bar opens its own records', async () => {
  const { xs, series } = await readComparedChart(ask, compared, chartBy('day:month'))
  assert.equal(xs.length, 3)
  assert.deepEqual(series.map((one) => [one.label, one.then, one.values]), [['Q1 2026', false, [3, 0, 4]], ['Q4 2025', true, [8, 0, 16]]])
  xs.forEach((one, at) => {
    assert.equal(totalOf([...compared.now.domain, ...one.domain]), series[0].values[at])
    assert.equal(totalOf([...compared.then.domain, ...one.before]), series[1].values[at])
  })
})

test('compared: by a name, whoever is in either time stands there once, in the order asked for', async () => {
  const { xs, series } = await readComparedChart(ask, compared, chartBy('who', 'desc'))
  assert.deepEqual(xs.map((one) => one.label), ['ada', 'bob', 'cid'])
  assert.deepEqual(series.map((one) => one.values), [[5, 2, 0], [8, 0, 16]])
  assert.deepEqual((await readComparedChart(ask, compared, chartBy('who', 'asc'))).xs.map((one) => one.label), ['cid', 'bob', 'ada'])
  const whole = await readComparedChart(ask, compared, chartBy(''))
  assert.deepEqual(whole.series.map((one) => one.values), [[7], [24]])
})

test('compared: a time that is longer than the other ends beside nothing', async () => {
  const shorter = { ...compared, then: time('October', '2025-10-01', '2025-11-01') }
  const { xs, series } = await readComparedChart(ask, shorter, chartBy('day:month'))
  assert.deepEqual(series[1].values, [8, 0, 0])
  assert.deepEqual(xs.map((one) => one.before === null), [false, true, true])
})

test('compared: the parts of the calendar a time runs through', () => {
  const span = (from, to) => [{ start: Date.parse(from), stop: Date.parse(to) }]
  const { day } = fields
  assert.deepEqual(partsWithin(span('2026-01-01', '2026-04-01'), { by: 'quarter', field: day }), ['2026-01-01'])
  assert.deepEqual(partsWithin(span('2025-11-01', '2026-02-01'), { by: 'year', field: day }), ['2025-01-01', '2026-01-01'])
  assert.deepEqual(partsWithin(span('2026-02-01', '2026-03-01'), { by: 'week', field: day }), ['2026-01-26', '2026-02-02', '2026-02-09', '2026-02-16', '2026-02-23'])
  assert.equal(partsWithin(span('2024-02-01', '2024-03-01'), { by: 'day', field: day }).length, 29)
  const hours = partsWithin(span('2026-01-01', '2026-02-01'), { by: 'hour', field: fields.at })
  assert.deepEqual([hours.length, hours[0], hours.at(-1)], [31 * 24, '2026-01-01 00:00:00', '2026-01-31 23:00:00'])
  // Two times that touch the same part name it once.
  assert.deepEqual(partsWithin([...span('2026-01-01', '2026-02-01'), ...span('2026-02-01', '2026-03-01')], { by: 'quarter', field: day }), ['2026-01-01'])
})

test('compared: a change is measured by what was before, and by nothing where nothing was', () => {
  assert.deepEqual([changeOf(3, 2), changeOf(1, 2), changeOf(0, 2), changeOf(-1, -2), changeOf(null, 4), changeOf(3, 0), changeOf(3, null)], [50, -50, -100, 50, -100, null, null])
  assert.deepEqual([showChange(50), showChange(-50), showChange(null)], ['+50.0%', '-50.0%', ''])
})

test('compared: a pie is drawn as bars, and what colours were for is set aside', () => {
  assert.deepEqual(['pie', 'bar', 'line'].map((kind) => drawnCompared({ kind, stacked: true }).kind), ['bar', 'bar', 'line'])
  assert.equal(drawnCompared({ kind: 'bar', stacked: true }).stacked, false)
})

test('compared: a pivot table has the rows of both times, and the cells of each', async () => {
  const pivot = { measures: [amount], rows: [dimensionFrom('who', fields)], cols: [] }
  const table = await readComparedPivot(ask, compared, pivot, new Map())
  assert.deepEqual(table.row.children.map((one) => one.label).sort(), ['ada', 'bob', 'cid'])
  assert.deepEqual(table.times, ['Q1 2026', 'Q4 2025'])
  const sumOf = (cells) => [...cells.values()].map((one) => (Array.isArray(one) ? one[0] : one))
  assert.deepEqual([Math.max(...sumOf(table.cells)), Math.max(...sumOf(table.before))], [7, 24])
})
