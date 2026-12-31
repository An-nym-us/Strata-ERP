// Tests the tables on the dashboards of Studio (apps/studio/editor/src/dashboards/table.js and EditTable.vue): what they ask, which lines
// and columns come of the answers and in what order, and what their maker can say of them. The server is pretended. Run by itself:
//   node --import ./client/tests/client-loader.mjs --test tests/apps/dashboards-tables.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { reactive } from 'vue'

import { loadComponent, moduleOf } from '../../client/tests/component.js'

globalThis.localStorage = { getItem: () => null, setItem() {} } // the client reads its language as it starts
const { api, session } = await import('@client/server/api.js')
const { setFormats } = await import('@client/server/moments.js')
const load = (name) => import(`../../apps/studio/editor/src/dashboards/${name}`)
const { fitting, newTile } = await load('choices.js')
const { waysToShow } = await load('measured.js')
const { readTile } = await load('reading.js')
const { hasPivot, pivotOf } = await load('table.js')
const { sentences } = await load('words.js')

const fieldOf = (name, type, more = {}) => ({ name, type, label: name, sortable: true, searchable: true, ...more })
const FIELDS = [
  fieldOf('day', 'date'),
  fieldOf('state', 'selection', { selection: [{ value: 'draft', label: 'Open' }, { value: 'sale', label: 'Sold' }] }),
  fieldOf('buyer_id', 'many2one', { model: 'res.partner' }),
  fieldOf('amount', 'float', { aggregator: 'sum' }),
  fieldOf('pieces', 'integer', { aggregator: 'sum' }),
]
const SOLD = Object.fromEntries([...FIELDS, fieldOf('note', 'char')].map((field) => [field.name, field]))
const TODAY = Date.parse('2026-12-24T00:00:00Z')
const TABLE = { id: 't1', type: 'table', model: 'sale.order', by: 'buyer_id', values: ['__count'], col: 1, row: 1, span: 8, rows: 9 }
const [ADA, BO, CY] = [[1, 'Ada'], [2, 'Bo'], [3, 'Cy']]
const month = (nth) => [`2026-${String(nth).padStart(2, '0')}-01`, `month ${nth}`]

beforeEach(() => {
  session.user = { uid: 7, name: 'Anna', companies: [{ id: 1 }] }
  setFormats({ tz: 'UTC' })
})

// Reads a table from a server that knows these `answers`, { "what is grouped by": rows }, where `sides` are the groups that are the
// largest. Gives what came of it, and the questions.
async function readFrom({ sides, ...answers }, more = {}) {
  const asked = []
  const ask = async (action, body) => {
    asked.push(body)
    const by = body.groupby.join()
    return { groups: (body.order ? sides[by] : answers[by]) || [] }
  }
  return { said: await readTile(ask, { ...TABLE, ...more }, SOLD, TODAY, []), asked }
}
const linesOf = ({ said }) => said.lines.map((line) => [line.label, ...line.cells.flat(), ...line.all].join(' '))
const columnsOf = ({ said }) => said.columns.map((column) => [column.label, ...column.all].join(' '))

test('a table asks for its cells and for every total, and adds nothing up itself', async () => {
  const read = await readFrom({
    sides: { buyer_id: [[ADA, 50], [BO, 40]], state: [['sale', 48], ['draft', 30]] },
    'buyer_id,state': [[ADA, 'sale', 50], [BO, 'sale', 45], [BO, 'draft', 30]],
    buyer_id: [[ADA, 50], [BO, 40]],
    state: [['sale', 48], ['draft', 30]],
    '': [[44]],
  }, { across: 'state', values: ['amount'], how: 'avg', rules: [['state', '!=', 'cancel']] })
  assert.deepEqual([linesOf(read), columnsOf(read), read.said.all], [['Ada  50 50', 'Bo 30 45 40'], ['Open 30', 'Sold 48'], [44]], 'choices stand as the field has them')
  assert.equal(read.said.lines[0].cells[0][0], null, 'nothing sold has no average')
  const questions = read.asked.map(({ groupby, aggregates, order = '' }) => [groupby.join(), aggregates.join(), order].join(' ').trim())
  assert.deepEqual(questions, ['buyer_id amount:avg amount:avg desc', 'state amount:avg amount:avg desc', 'buyer_id amount:avg', 'state amount:avg', 'buyer_id,state amount:avg', 'amount:avg'])
  assert.ok(read.asked.every(({ domain }) => JSON.stringify(domain) === '[["state","!=","cancel"]]'), 'where all are shown none are named')
})

test('a table shows the twenty largest and eight columns, says so, and its totals count all', async () => {
  const many = (most, start = 0) => Array.from({ length: most }, (_, at) => [[start + at + 1, `P${start + at + 1}`], 100 - at])
  const read = await readFrom({
    sides: { buyer_id: many(21), state: [['sale', 9], ['draft', 3]] },
    'buyer_id,state': [[[1, 'P1'], 'sale', 100]],
    buyer_id: many(20),
    state: [['sale', 900], ['draft', 300]],
    '': [[1200]],
  }, { across: 'state' })
  assert.deepEqual([read.said.lines.length, read.said.cut, read.said.all, columnsOf(read)], [20, { lines: 'groups', columns: '' }, [1200], ['Open 300', 'Sold 900']])
  const [ofLines, ofColumns, ofCells, ofAll] = read.asked.slice(2).map(({ domain }) => JSON.stringify(domain))
  assert.deepEqual([ofCells, ofLines.includes('["buyer_id","=",20]'), ofLines.includes('["buyer_id","=",21]')], [ofLines, true, false], 'only those that are shown are asked for')
  assert.deepEqual([ofColumns, ofAll], ['[]', '[]'], 'the totals are of those that are not shown as well')
  const months = Array.from({ length: 10 }, (_, at) => [month(12 - at), at])
  const wide = await readFrom({ sides: { buyer_id: [[ADA, 1]], 'day:month': [...months, [null, 90]] }, 'buyer_id,day:month': [[ADA, month(12), 1]], buyer_id: [[ADA, 1]], 'day:month': [...months, [null, 90]], '': [[7]] }, { across: 'day', across_part: 'month' })
  assert.deepEqual(wide.said.columns.map((column) => column.label), [5, 6, 7, 8, 9, 10, 11, 12].map((nth) => `month ${nth}`), 'the latest, from old to new')
  assert.equal(wide.said.cut.columns, 'dates')
})

test('the lines of a table stand by their first number, or by name, and dates the latest first', async () => {
  const totals = [[ADA, 5, 0], [BO, 9, 1], [CY, null, 7], [null, 6, 2]]
  const answers = { sides: { buyer_id: totals.map(([who, first]) => [who, first]) }, buyer_id: totals, '': [[4, 5]] }
  const labels = async (order) => (await readFrom(answers, { values: ['amount', 'pieces'], how: 'max', order })).said.lines.map((line) => line.key)
  const [ada, bo, cy, none] = (await readFrom({ ...answers, buyer_id: totals }, { values: ['amount', 'pieces'], how: 'max', order: 'name' })).said.lines.map((line) => line.key)
  assert.deepEqual([await labels(''), await labels('asc'), await labels('name')], [[bo, none, ada, cy], [ada, none, bo, cy], [ada, bo, cy, none]], 'what has no number comes last either way')
  const days = [[month(3), 1], [month(2), 9], [null, 5]]
  const byMonth = await readFrom({ sides: { 'day:month': [days[2], days[0], days[1]] }, 'day:month': days, '': [[15]] }, { by: 'day', part: 'month' })
  assert.deepEqual(byMonth.said.lines.map((line) => line.all[0]), [1, 9, 5])
  assert.deepEqual([byMonth.said.across, byMonth.said.columns, byMonth.said.lines[0].cells], [null, [], []], 'one column alone')
})

test('columns without an order of their own stand the largest first, and one without a number last', async () => {
  const buyers = [[ADA, -5], [BO, -2], [CY, null]]
  const read = await readFrom({ sides: { state: [['sale', 1]], buyer_id: [buyers[2], buyers[0], buyers[1]] }, 'state,buyer_id': [], state: [['sale', 1]], buyer_id: buyers, '': [[1]] }, { by: 'state', across: 'buyer_id', values: ['amount'], how: 'avg' })
  assert.deepEqual(read.said.columns.map((column) => column.label), ['Bo', 'Ada', 'Cy'])
})

test('whole numbers stand by their size where a table goes by name', async () => {
  const days = [[20, 1], [9, 5], [null, 7], [-3, 2], [10, 4]]
  const read = await readFrom({ sides: { pieces: days }, pieces: days, '': [[19]] }, { by: 'pieces', order: 'name' })
  assert.deepEqual(read.said.lines.map((line) => line.all[0]), [2, 5, 4, 1, 7])
})

test('no text at all and an empty one are two lines, each with its own numbers', async () => {
  const notes = [['Ghent', 10], [null, 3], ['', 2]]
  const read = await readFrom({ sides: { note: notes, state: [['sale', 15]] }, 'note,state': notes.map(([note, number]) => [note, 'sale', number]), note: notes, state: [['sale', 15]], '': [[15]] }, { by: 'note', across: 'state' })
  assert.deepEqual(linesOf(read).map((line) => line.replace(/^\D+/u, '')), ['10 10', '3 3', '2 2'])
  assert.equal(new Set(read.said.lines.map((line) => line.key)).size, 3)
})

test('what comes or goes between two questions is drawn only where all answers have it', async () => {
  const read = await readFrom({ sides: { buyer_id: [[ADA, 2], [BO, 1]], state: [['sale', 3], ['draft', 1]] }, 'buyer_id,state': [[ADA, 'sale', 2], [CY, 'sale', 1]], buyer_id: [[ADA, 2], [CY, 1]], state: [['sale', 3]], '': [] }, { across: 'state' })
  assert.deepEqual([linesOf(read), columnsOf(read), read.said.all], [['Ada 2 2'], ['Sold 3'], [null]])
})

test('a cell that adds up to nothing is 0, and one without records has no number', async () => {
  const read = await readFrom({ sides: { buyer_id: [[ADA, 0]], state: [['sale', 0], ['draft', 0]] }, 'buyer_id,state': [[ADA, 'sale', null, 3]], buyer_id: [[ADA, null, 3]], state: [['sale', null, 3], ['draft', 0, 0]], '': [[null, 3]] }, { across: 'state', values: ['amount', '__count'] })
  assert.deepEqual([read.said.lines[0].cells, read.said.all], [[[null, null], [0, 3]], [0, 3]])
  await assert.rejects(readFrom({ sides: {} }, { by: 'gone' }))
  await assert.rejects(readFrom({ sides: {} }, { across: 'gone' }))
  await assert.rejects(readFrom({ sides: {} }, { values: ['gone'] }))
})

test('an average of whole numbers is written as one, in a table as in a number', () => {
  const [whole, money] = ['pieces', 'amount'].map((name) => ({ name, field: SOLD[name] }))
  assert.deepEqual([waysToShow({ how: 'avg' }, whole).show(2.25), waysToShow({ how: 'avg' }, whole).digits, waysToShow({}, whole).digits], ['2.3', 1, 0])
  assert.equal(waysToShow({ how: 'avg' }, money).show(2.25), waysToShow({}, money).show(2.25))
})

test('the whole table is the one of the menu, where that has such a kind of view', async () => {
  const { said } = await readFrom({ sides: { buyer_id: [], state: [] } }, { across: 'state', values: ['amount', '__count'] })
  assert.deepEqual(pivotOf(said), { v: 'pivot', r: 'amount+__count,buyer_id,state' })
  assert.equal(pivotOf((await readFrom({ sides: { 'day:month': [] } }, { by: 'day', part: 'month' })).said).r, '__count,day:month,')
  api.action = async (id) => ({ id, view_mode: id === 301 ? ['list', 'pivot'] : ['list'] })
  const menuOf = (id) => [{ id: 1, action: { id, res_model: 'sale.order' } }]
  assert.deepEqual([await hasPivot(menuOf(301), 'sale.order'), await hasPivot(menuOf(302), 'sale.order'), await hasPivot(menuOf(301), 'res.partner')], [true, false, false])
})

// ---- what its maker can say ----

const fits = fitting(FIELDS)
// The panel of a table, with its real script. What it says of the table is in `props.tile` at once.
async function panelOf(more = {}) {
  const props = reactive({ tile: { ...TABLE, ...more }, fits })
  globalThis.side = { say: (changed) => Object.assign(props.tile, changed) }
  const own = moduleOf('export const useSide = () => globalThis.side')
  const { setup } = await loadComponent(new URL('../../apps/studio/editor/src/dashboards/EditTable.vue', import.meta.url), { '../kit/own-side.js': own })
  return { panel: setup(props, { emit() {}, expose() {} }), props }
}

test('nothing stands along both sides of a table, and what belongs to a date goes with it', async () => {
  const { panel, props } = await panelOf({ across: 'state', order: 'name' })
  const said = () => ['by', 'part', 'across', 'across_part', 'order'].map((key) => props.tile[key] || '').join()
  const offered = () => panel.forColumns.value.map(([name]) => name)
  const without = (by) => ['', ...fits.groups.map(([name]) => name).filter((name) => name !== by)]
  assert.deepEqual(offered(), without('buyer_id'))
  assert.ok(offered().length > 2 && offered().includes('state'))
  panel.setBy('state')
  assert.deepEqual([said(), offered()], ['state,,,,name', without('state')])
  panel.setAcross('day')
  assert.deepEqual([said(), panel.acrossPart.value, panel.acrossParts.value.length > 3], ['state,,day,month,name', 'month', true])
  panel.setAcrossPart('year')
  panel.setBy('buyer_id')
  assert.equal(said(), 'buyer_id,,day,year,name')
  panel.setBy('day')
  assert.deepEqual([said(), panel.parts.value.length > 3], ['day,month,,,', true], 'dates have an order of their own')
  panel.setAcross('')
  panel.setBy('state')
  assert.equal(said(), 'state,,,,')
})

test('a table counts one to three things, each once, and how is asked only where a number is among them', async () => {
  const { panel, props } = await panelOf()
  const free = () => panel.free.value.map(([name]) => name).join()
  assert.deepEqual([free(), panel.isMeasured(props.tile.values), panel.labelOf('__count'), panel.labelOf('gone')], ['amount,pieces', false, 'How many there are', 'gone'])
  panel.add('amount')
  props.tile.how = 'avg'
  panel.add('')
  assert.deepEqual([props.tile.values, free(), panel.isMeasured(props.tile.values)], [['__count', 'amount'], 'pieces', true])
  panel.add('pieces')
  assert.deepEqual([props.tile.values, free(), props.tile.how], [['__count', 'amount', 'pieces'], '', 'avg'], 'three at the most')
  panel.takeOff('__count')
  assert.deepEqual([props.tile.values, props.tile.how], [['amount', 'pieces'], 'avg'])
  Object.assign(props.tile, { values: ['__count', 'amount'] })
  panel.takeOff('amount')
  assert.deepEqual([props.tile.values, props.tile.how], [['__count'], ''])
})

test('a new table counts by the field that says most, and by month where that is a date', () => {
  const { by, values, part, span, rows, title } = newTile('table', { model: 'sale.order', label: 'Orders' }, fits, ['buyer_id'])
  assert.deepEqual([by, values, part, span, rows, title], ['buyer_id', ['__count'], undefined, 8, 9, 'Orders'])
  assert.equal(newTile('table', { model: 'sale.order', label: 'Orders' }, fits, ['day']).part, 'month')
})

test('what changed in a table is told of in its own words', () => {
  const told = (more) => sentences({ name: '', place: '', roles: [], items: [TABLE] }, { name: '', place: '', roles: [], items: [{ ...TABLE, ...more }] }, { placeName: String, roleName: String, isNew: false })
  assert.deepEqual([told({ by: 'state' }), told({ across: 'state' }), told({ values: ['amount'] })].flat(), ['"A table" changed: what its lines stand for', '"A table" changed: what its columns stand for', '"A table" changed: what is counted'])
})
