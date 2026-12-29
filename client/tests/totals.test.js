// Charts and pivot tables with no browser: what their views say, what they ask the server for,
// and that what they show adds up. A small table of records stands in for the server: it
// answers read_group the way the server does, so that every total here is worked out twice.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { reactive } from 'vue'
import { loadComponent, moduleOf } from './component.js'
import { inTurn } from '../src/shared/in-turn.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
const { arranged, chartFrom, chartText, coloursOf, OTHERS, readChart, SERIES, slicesOf } = await import('../src/charts/chart.js')
const { inGroup } = await import('../src/shared/domain.js')
const { COUNT, dimensionFrom, dimensionsOf, fillDates, groupOf, measureParts, measuresOf, showMeasure } = await import('../src/charts/measures.js')
const { setFormats } = await import('../src/server/moments.js')
const { cellKey, columnsOf, pivotFrom, pivotText, readPivot, rowsOf, shadesOf } = await import('../src/charts/pivot.js')
const { formatGroup } = await import('../src/shared/words.js')
const { parseXml } = await import('../src/views/xml.js')

const field = (name, type, more = {}) => [name, { name, type, label: name, searchable: true, sortable: true, ...more }]
const fields = Object.fromEntries([
  field('id', 'integer'),
  field('who', 'many2one', { model: 'res.partner' }),
  field('state', 'selection', { selection: [{ value: 'b', label: 'Bravo' }, { value: 'a', label: 'Alpha' }, { value: 'c', label: 'Charlie' }] }),
  field('day', 'date'),
  field('at', 'datetime'),
  field('tags', 'many2many', { model: 'tag' }),
  field('late', 'boolean'),
  field('amount', 'float', { digits: 2 }),
  field('size', 'integer'),
  field('sequence', 'integer'),
  field('color', 'integer'),
  field('worked', 'float', { searchable: false, sortable: false }),
  field('company_id', 'many2one', { model: 'res.company' }),
  field('notes', 'text'),
])
const measures = measuresOf(fields)
const amount = measures.find((one) => one.name === 'amount')
const count = measures.find((one) => one.name === COUNT)
const dim = (text) => dimensionFrom(text, fields)

// ---- a table that answers as the server does ------------------------------------------------

const records = Array.from({ length: 900 }, (_, at) => ({
  who: at % 11 === 0 ? null : 1 + ((at * 37) % 71),
  state: ['a', 'b', 'c', null][(at * 7) % 4],
  day: at % 13 === 0 ? null : `2026-${String(1 + ((at * 5) % 12)).padStart(2, '0')}-15`,
  tags: [1, 2, 3].filter((tag) => at % (tag + 1) === 0),
  amount: (at % 9) * 1.25,
}))
const month = (text) => (text ? `${text.slice(0, 7)}-01` : null)
const valuesOf = (record, spec) => {
  const [name, by] = spec.split(':')
  const value = record[name]
  return name === 'tags' ? (value.length ? value : [null]) : [by === 'month' ? month(value) : value]
}
function meets(record, domain) {
  // Read from the end, as the server does: each sign finds what it applies to already there.
  const done = []
  for (const item of [...domain].reverse()) {
    if (item === '|' || item === '&') {
      const [one, other] = [done.pop(), done.pop()]
      done.push(item === '|' ? one || other : one && other)
    } else if (item === '!') {
      const one = done.pop()
      done.push(one === null ? null : !one)
    } else {
      const [name, sign, value] = item
      const own = record[name]
      if (Array.isArray(own)) {
        done.push(value === false ? own.length === 0 : own.includes(value))
      } else if (own === null) {
        done.push(value === false ? sign === '=' : null) // neither true nor false, as in a database
      } else {
        done.push({ '=': own === value, '>=': own >= value, '<': own < value }[sign])
      }
    }
  }
  return done.every((one) => one === true)
}
// The groups of one question, as the server's read_group gives them.
const answerOf = ({ domain, groupby, aggregates, order, limit }) => {
  const groups = new Map()
  for (const record of records.filter((one) => meets(one, domain))) {
    for (const key of groupby.reduce((keys, spec) => keys.flatMap((start) => valuesOf(record, spec).map((value) => [...start, value])), [[]])) {
      const text = JSON.stringify(key)
      const totals = groups.get(text) || [...key, ...aggregates.map(() => 0)]
      aggregates.forEach((one, at) => (totals[key.length + at] += one === COUNT ? 1 : record[one.split(':')[0]]))
      groups.set(text, totals)
    }
  }
  const column = order ? [...groupby, ...aggregates].indexOf(order.replace(' desc', '')) : 0
  const rows = [...groups.values()].sort((one, other) => (one[column] === null ? 1 : other[column] === null ? -1 : (one[column] < other[column] ? -1 : one[column] > other[column] ? 1 : 0) * (order ? -1 : 1)))
  return { groups: limit ? rows.slice(0, limit) : rows }
}
// The questions asked, and the server's read_group, with grouping sets read as each on its own; a list of links is refused in
// a set, as there.
const questions = []
const ask = async ({ domain, groupby, aggregates, order, limit, grouping_sets: sets }) => {
  questions.push(groupby)
  if (!sets) {
    return answerOf({ domain, groupby, aggregates, order, limit })
  }
  if (groupby.includes('tags')) {
    throw new Error('grouping sets do not group by a list of links')
  }
  const each = sets.map((set) => answerOf({ domain, groupby: set, aggregates }))
  const lines = each.reduce((all, got) => all + got.groups.length, 0)
  return { sets: each.map((got) => got.groups), more: Boolean(limit) && lines > limit }
}
// What `read` found, and how many questions it asked for it.
const countAsks = async (read) => {
  const before = questions.length
  const found = await read()
  return { found, asks: questions.length - before }
}
const sum = (numbers) => numbers.reduce((total, one) => total + one, 0)
const whole = sum(records.map((one) => one.amount))

// ---- what can be chosen -------------------------------------------------------------------------

test('measures: the count and every kept number that means something', () => {
  assert.deepEqual(measures.map((one) => one.name).sort(), [COUNT, 'amount', 'size'])
  assert.deepEqual(measuresOf(fields, ['size']).map((one) => one.name), [COUNT, 'amount'])
  assert.equal(showMeasure(amount, 1234.5), '1,234.50')
  assert.equal(showMeasure(count, 1234), '1,234')
  assert.equal(showMeasure(amount, undefined), '')
})

test('dimensions: what records can be grouped by, and no company to someone who works in one', () => {
  const names = (companies) => dimensionsOf(fields, companies).map((one) => one.name)
  assert.ok(names(2).includes('company_id'))
  assert.ok(!names(1).includes('company_id'))
  for (const name of ['id', 'amount', 'notes', 'sequence', 'color']) {
    assert.ok(!names(2).includes(name), name)
  }
  assert.deepEqual(dimensionsOf(fields, 1).find((one) => one.name === 'at').parts, ['year', 'quarter', 'month', 'week', 'day', 'hour'])
  assert.equal(dim('day').text, 'day:month')
  assert.equal(dim('day:hour').text, 'day:month') // a day has no hours
  assert.equal(dim('at:hour').text, 'at:hour')
  assert.equal(dim('constructor'), null)
  assert.equal(dim('notes'), null)
})

test('view: measures, groupings and what is hidden', () => {
  const arch = parseXml('<graph type="line"><field name="who"/><field name="day" interval="week"/><field name="amount" type="measure"/><field name="size" invisible="1"/><field name="state" invisible="context.get(\'default_state\', False)"/></graph>')
  const parts = measureParts(arch, fields, { context: { default_state: 'a' } })
  assert.deepEqual(parts.groups.map((one) => one.text), ['who', 'day:week'])
  assert.deepEqual(parts.measures, ['amount'])
  assert.deepEqual(parts.hidden, ['size', 'state'])
  const chart = chartFrom('', parts, fields, measures)
  assert.equal(chartText(chart), 'line,amount,who,day:week,stacked,')
  assert.equal(chartText(chartFrom('', parts, fields, measures, ['state', 'day:week'])), 'line,amount,state,day:week,stacked,')
  assert.equal(chartText(chartFrom(chartText(chart), parts, fields, measures)), chartText(chart))
  assert.equal(chartText(chartFrom('odd,nothing,nobody,who,,up', parts, fields, measures)), 'bar,amount,who,,,')
  assert.deepEqual(measureParts(null, fields).groups, [])
})

// ---- groups ---------------------------------------------------------------------------------------

test('groups: a moment is grouped on the person\'s clock and found again by its limits there', () => {
  setFormats({ tz: 'America/Chicago', date_format: 'iso', time_format: '24' })
  assert.deepEqual(inGroup('at', '2026-12-11 00:00:00', 'day', 'datetime'), [['at', '>=', '2026-12-11 06:00:00'], ['at', '<', '2026-12-12 06:00:00']])
  assert.deepEqual(inGroup('at', '2026-12-11 21:00:00', 'hour', 'datetime'), [['at', '>=', '2026-12-12 03:00:00'], ['at', '<', '2026-12-12 04:00:00']])
  // The day the clocks go forward has 23 hours.
  assert.deepEqual(inGroup('at', '2026-03-08 00:00:00', 'day', 'datetime'), [['at', '>=', '2026-03-08 06:00:00'], ['at', '<', '2026-03-09 05:00:00']])
  assert.deepEqual(inGroup('day', '2026-12-01', 'month'), [['day', '>=', '2026-12-01'], ['day', '<', '2027-01-01']])
  assert.equal(formatGroup('2026-12-11 21:00:00', fields.at, 'hour'), '2026-12-11 21:00')
  assert.equal(formatGroup(false, fields.late), 'No')
  assert.deepEqual(groupOf([7, 'Ada'], dim('who')), { value: 7, key: '7', label: 'Ada' })
  assert.deepEqual(groupOf(null, dim('who')), { value: null, key: '', label: 'None' })
  setFormats({})
})

test('groups: dates with nothing in them are filled in', () => {
  assert.deepEqual(fillDates(['2025-11-01', '2026-02-01'], 'month'), ['2025-11-01', '2025-12-01', '2026-01-01', '2026-02-01'])
  assert.deepEqual(fillDates(['2026-12-28', '2027-01-11'], 'week'), ['2026-12-28', '2027-01-04', '2027-01-11'])
  assert.deepEqual(fillDates(['2026-01-01 22:00:00', '2026-01-02 01:00:00'], 'hour').length, 4)
  assert.deepEqual(fillDates(['2020-01-01', '2026-07-01'], 'quarter').length, 27)
  assert.deepEqual(fillDates(['1900-01-01', '2026-01-01'], 'day'), ['1900-01-01', '2026-01-01'])
  assert.deepEqual(fillDates(['2026-01-01'], 'day'), ['2026-01-01'])
})

// ---- charts ---------------------------------------------------------------------------------------

test('chart: however many groups there are, the bars add up to the whole, and each opens what it counts', async () => {
  const chart = { x: dim('who'), by: dim('state'), measure: amount, order: '' }
  const { found: { xs, series, cut }, asks } = await countAsks(() => readChart(ask, [], chart))
  assert.ok(asks <= 4)
  assert.equal(cut, '')
  assert.equal(xs.length, 51)
  assert.equal(xs[50].key, OTHERS)
  assert.ok(Math.abs(sum(xs.map((one) => one.total)) - whole) < 1e-9)
  for (const [at, one] of xs.entries()) {
    assert.ok(Math.abs(sum(series.map((group) => group.values[at])) - one.total) < 1e-9, one.label)
    assert.ok(Math.abs(sum(records.filter((record) => meets(record, one.domain)).map((record) => record.amount)) - one.total) < 1e-9, one.label)
    for (const group of series) {
      const behind = records.filter((record) => meets(record, one.domain) && meets(record, group.domain))
      assert.ok(Math.abs(sum(behind.map((record) => record.amount)) - group.values[at]) < 1e-9, `${one.label} / ${group.label}`)
    }
  }
})

test('chart: many series are folded into one for the rest', async () => {
  const { xs, series } = await readChart(ask, [], { x: dim('state'), by: dim('who'), measure: count, order: '' })
  assert.deepEqual(xs.map((one) => one.label), ['Bravo', 'Alpha', 'Charlie', 'None']) // as the field lists them
  assert.equal(series.length, SERIES + 1)
  const rest = series[SERIES]
  assert.equal(rest.key, OTHERS)
  xs.forEach((one, at) => {
    assert.equal(sum(series.map((group) => group.values[at])), one.total)
    assert.equal(records.filter((record) => meets(record, one.domain) && meets(record, rest.domain)).length, rest.values[at])
  })
})

test('chart: months in order with the empty ones, tags counted once each, nothing to group by', async () => {
  const { xs } = await readChart(ask, [['who', '=', 5]], { x: dim('day'), by: null, measure: count, order: '' })
  const keys = xs.map((one) => one.key).filter(Boolean)
  assert.deepEqual(keys, [...keys].sort())
  assert.ok(xs.length >= keys.length)
  const tags = await readChart(ask, [], { x: dim('state'), by: dim('tags'), measure: count, order: 'desc' })
  assert.ok(tags.series.every((one) => one.key !== OTHERS))
  assert.ok(tags.xs.every((one, at) => at === 0 || tags.xs[at - 1].total >= one.total))
  const all = await readChart(ask, [], { x: null, by: null, measure: count, order: '' })
  assert.deepEqual(all.series[0].values, [records.length])
})

test('chart: order', () => {
  const groups = [{ value: null, total: 9 }, { value: 'c', total: 1 }, { value: 'b', total: 5 }]
  assert.deepEqual(arranged(groups, dim('state'), '').map((one) => one.value), ['b', 'c', null])
  assert.deepEqual(arranged(groups, dim('state'), 'desc').map((one) => one.value), [null, 'b', 'c'])
  assert.deepEqual(arranged(groups, dim('who'), 'asc').map((one) => one.value), ['c', 'b', null])
})

test('chart: a pie shows the largest and the rest as one', () => {
  const xs = Array.from({ length: 12 }, (_, at) => ({ key: `k${at}`, label: `k${at}`, total: at, domain: [['id', '=', at]] }))
  const slices = slicesOf(xs)
  assert.equal(slices.length, SERIES + 1)
  assert.equal(slices[0].key, 'k11')
  assert.equal(slices[SERIES].total, 1 + 2 + 3)
  assert.deepEqual(slices[SERIES].domain, ['|', '|', ['id', '=', 3], ['id', '=', 2], ['id', '=', 1]])
  assert.equal(slicesOf(xs.slice(0, 3)).length, 2) // one of nothing is no slice
})

test('colours: each keeps its own when others go, and no two on screen are the same', () => {
  assert.deepEqual(coloursOf('m/f', ['a', 'b', 'c', OTHERS]), [0, 1, 2, -1])
  assert.deepEqual(coloursOf('m/f', ['c', 'a']), [2, 0])
  assert.deepEqual(coloursOf('m/f', ['d', 'c']), [3, 2])
  const many = coloursOf('m/f', ['p', 'q', 'r', 's', 't', 'u', 'v', 'a'])
  assert.equal(new Set(many).size, 8)
  assert.equal(many[7], 0)
})

// ---- pivot tables -----------------------------------------------------------------------------------

test('pivot: what the view and the address say', () => {
  const parts = measureParts(parseXml('<pivot display_quantity="1"><field name="who" type="row"/><field name="day" type="col"/><field name="amount" type="measure"/></pivot>'), fields)
  const pivot = pivotFrom('', parts, fields, measures)
  assert.equal(pivotText(pivot), `amount+${COUNT},who,day:month`)
  assert.equal(pivotText(pivotFrom(pivotText(pivot), parts, fields, measures)), pivotText(pivot))
  assert.equal(pivotText(pivotFrom('', parts, fields, measures, ['state', 'late'])), `amount+${COUNT},state+late+who,day:month`)
  assert.equal(pivotText(pivotFrom(`${COUNT},state+state,state`, parts, fields, measures)), `${COUNT},state,`)
  assert.equal(pivotText(pivotFrom('', measureParts(parseXml('<pivot/>'), fields), fields, measures)), `${COUNT},,`)
})

test('pivot: every cell is the total of the records it opens, at every level', async () => {
  const pivot = { measures: [amount, count], rows: [dim('state'), dim('tags')], cols: [dim('day'), dim('state')].slice(0, 1) }
  const read = await readPivot(ask, [], pivot, new Map())
  const rows = rowsOf(read.row, read.cells, null)
  const { columns, lines, depth } = columnsOf(read.column)
  assert.equal(depth, 1)
  assert.equal(columns[columns.length - 1], read.column)
  assert.equal(sum(lines[0].map((one) => one.span)), columns.length - 1)
  assert.ok(rows.length > 10)
  for (const row of rows) {
    for (const column of columns) {
      const behind = records.filter((record) => meets(record, [...row.domain, ...column.domain]))
      const [total, many] = read.cells.get(cellKey(row, column)) || [0, 0]
      assert.equal(many, behind.length, `${row.key} ${column.key}`)
      assert.ok(Math.abs(total - sum(behind.map((record) => record.amount))) < 1e-9)
    }
  }
  // Sorted by a number, the groups of each level among themselves.
  const sorted = rowsOf(read.row, read.cells, { column: read.column.key, measure: 1, desc: true }).filter((row) => row.depth === 1)
  const counts = sorted.map((row) => read.cells.get(cellKey(row, read.column))[1])
  assert.deepEqual(counts, [...counts].sort((one, other) => other - one))
  const shade = shadesOf(rows, columns, read.cells, pivot.measures)
  const leaves = rows.filter((row) => !row.children.length)
  const shades = leaves.flatMap((row) => columns.map((column) => shade(row, column, 1)))
  assert.equal(Math.max(...shades), 1)
  assert.equal(shade(read.row, columns[0], 1), 0)
})

test('pivot: what is closed is not asked for, and opening one opens only that', async () => {
  const pivot = { measures: [count], rows: [dim('state'), dim('who')], cols: [] }
  const closed = new Map([['["a"]', false], ['["b"]', false], ['["c"]', false], ['[""]', false]])
  const read = await readPivot(ask, [], pivot, closed)
  assert.equal(rowsOf(read.row, read.cells, null).length, 5)
  const opened = await readPivot(ask, [], pivot, new Map([...closed, ['["b"]', true]]))
  const under = opened.row.children.filter((node) => node.children.length)
  assert.deepEqual(under.map((node) => node.label), ['Bravo'])
  assert.equal(sum(under[0].children.map((node) => opened.cells.get(cellKey(node, opened.column))[0])), records.filter((one) => one.state === 'b').length)
  const shut = await readPivot(ask, [], pivot, new Map([['[]', false]]))
  assert.equal(rowsOf(shut.row, shut.cells, null).length, 1)
})

test('pivot: a level with too many columns is cut, and the totals still count everything', async () => {
  const read = await readPivot(ask, [], { measures: [count], rows: [dim('state')], cols: [dim('who')] }, new Map())
  assert.ok(read.cut)
  const { columns } = columnsOf(read.column)
  assert.equal(columns.length, read.most.columns + 1)
  for (const row of rowsOf(read.row, read.cells, null)) {
    assert.equal(read.cells.get(cellKey(row, read.column))[0], records.filter((record) => meets(record, row.domain)).length)
    for (const column of columns.slice(0, -1)) {
      assert.equal((read.cells.get(cellKey(row, column)) || [0])[0], records.filter((record) => meets(record, [...row.domain, ...column.domain])).length)
    }
  }
})

test('pivot: one question where grouping sets can be asked, the same table as level by level, and level by level where not', async () => {
  const levelByLevel = (body) => (body.grouping_sets ? Promise.reject(new Error('no sets here')) : ask(body))
  const shown = (read) => {
    const {columns} = columnsOf(read.column)
    return rowsOf(read.row, read.cells, null).map((row) => [row.key, ...columns.map((column) => JSON.stringify(read.cells.get(cellKey(row, column)) || null))].join(' '))
  }
  await inTurn([
    [{ measures: [amount, count], rows: [dim('state'), dim('who')], cols: [dim('day')] }, new Map()],
    [{ measures: [count], rows: [dim('state'), dim('who')], cols: [] }, new Map([['["a"]', false], ['["b"]', true]])],
    [{ measures: [count], rows: [dim('state')], cols: [dim('who')] }, new Map()], // a cut level
    [{ measures: [count], rows: [], cols: [] }, new Map()],
  ], async ([pivot, opened]) => {
    const { found: once, asks } = await countAsks(() => readPivot(ask, [['amount', '>', 1]], pivot, opened))
    assert.equal(asks, 1)
    const levels = await readPivot(levelByLevel, [['amount', '>', 1]], pivot, opened)
    assert.deepEqual(shown(once), shown(levels))
    assert.equal(once.cut, levels.cut)
  })
  const { found: linked, asks } = await countAsks(() => readPivot(ask, [], { measures: [count], rows: [dim('tags')], cols: [] }, new Map()))
  assert.ok(asks > 1) // refused in a set: asked level by level
  assert.equal(sum(linked.row.children.map((node) => linked.cells.get(cellKey(node, linked.column))[0])) >= records.length, true)
})

// ---- the pivot screen's own state ---------------------------------------------------------------

const pivotViewFile = new URL('../src/charts/PivotView.vue', import.meta.url)

const pivotTotalsStub = moduleOf('export const useTotals = (...args) => globalThis.pivotViewUseTotals(...args)')
const PivotView = await loadComponent(pivotViewFile, { './totals.js': pivotTotalsStub })

// A pivot screen whose totals helper is only what its actions need: the address, the fields and measures it works from,
// a load to count, and the data a read would have put there.
function pivotView(table) {
  const search = reactive({ view: { table, group: '' }, keep() {}, openWithin() {} })
  const data = reactive({ read: null, count: 0 })
  let loads = 0
  const state = {
    search,
    fields,
    parts: measureParts(parseXml('<pivot/>'), fields),
    measures,
    dimensions: [dim('who'), dim('state'), dim('day')],
    groupings: () => [],
    data,
    load: async () => {
      loads += 1
    },
    linked: true,
    follow() {},
  }
  globalThis.pivotViewUseTotals = () => state
  const {warn} = console
  console.warn = () => {} // setup() has no mounted component to register its hooks with here
  try {
    return { given: PivotView.setup({ action: { id: 1, res_model: 'sale.order' }, screens: { pivot: '' } }), search, data, loads: () => loads }
  } finally {
    console.warn = warn
  }
}

test('pivot: changing the rows, columns or measures clears the sort', async () => {
  const { given, search, data, loads } = pivotView(`amount+${COUNT},state,day:month`)
  const reload = async () => {
    data.read = { ...(await readPivot(ask, [], given.pivot.value, new Map())), pivot: given.pivot.value }
  }
  const sortFirst = () => {
    given.sortBy(given.heads.value.columns[0], 0)
    assert.ok(given.look.sort)
  }
  await reload()
  sortFirst()
  assert.equal(given.sortMark(given.heads.value.columns[0], 0), ' ▼')
  await given.drop('cols', 0)
  assert.equal(given.look.sort, null)
  assert.equal(given.sortMark(given.heads.value.columns[0], 0), '')
  assert.equal(search.view.table, `amount+${COUNT},state,`)
  await reload()
  sortFirst()
  await given.add('cols', 'who')
  assert.equal(given.look.sort, null)
  assert.equal(search.view.table, `amount+${COUNT},state,who`)
  await reload()
  sortFirst()
  await given.swap()
  assert.equal(given.look.sort, null)
  assert.equal(search.view.table, `amount+${COUNT},who,state`)
  await reload()
  sortFirst()
  await given.tick('amount')
  assert.equal(given.look.sort, null)
  assert.equal(search.view.table, `${COUNT},who,state`)
  await reload()
  sortFirst()
  await given.tick(COUNT)
  assert.ok(given.look.sort) // the last measure cannot be removed, so nothing changed and the sort stands
  assert.equal(search.view.table, `${COUNT},who,state`)
  assert.equal(loads(), 4)
})
