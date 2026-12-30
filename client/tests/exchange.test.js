// Unit tests of export and import as the screens do them: matching columns, reading how a file writes its days and numbers.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { loadComponent, moduleOf } from './component.js'
import { inTurn } from '../src/shared/in-turn.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')
const { badLines, exportable, fieldsOf, forgetFields, importable, matched, nameFieldOf, pivotRows, putBack, rootOf, samplesOf, usedOf, waysOf } = await import('../src/shared/exchange.js')

const FIELDS = [
  { name: 'name', label: 'Name', type: 'char' },
  { name: 'price', label: 'Unit Price', type: 'float' },
  { name: 'day', label: 'Day', type: 'date' },
  { name: 'partner_id', label: 'Customer', type: 'many2one', model: 'res.partner' },
  { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'line', inverse: 'order_id' },
  { name: 'total', label: 'Total', type: 'float', readonly: true },
  { name: 'photo', label: 'Photo', type: 'binary' },
]
const LINES = [
  { name: 'name', label: 'Name', type: 'char' },
  { name: 'order_id', label: 'Order', type: 'many2one', model: 'order' },
  { name: 'more_ids', label: 'More', type: 'one2many', model: 'more' },
]
const options = importable(FIELDS, (model) => (model === 'line' ? LINES : []))

test('what a file can hold of the records, and what its columns can be for', () => {
  assert.deepEqual(exportable(FIELDS).map((one) => one.name), ['partner_id', 'day', 'line_ids', 'name', 'total', 'price'])
  assert.equal(exportable(FIELDS)[0].model, 'res.partner')
  assert.deepEqual(options.map((one) => one.name), ['id', '.id', 'partner_id', 'partner_id/id', 'partner_id/.id', 'day', 'line_ids/name', 'name', 'price'])
  assert.deepEqual(importable([{ ...FIELDS[4], readonly: true }], () => LINES).length, 2)
})

test('columns find their fields by name or by label, each field once', () => {
  assert.deepEqual(matched(['name', 'UNIT  price *', 'Customer / External ID', 'Lines/Name', 'partner_id/.id', 'What', '', 'Name'], options), ['name', 'price', 'partner_id/id', 'line_ids/name', '', '', '', '']) // the customer has a column already
  assert.deepEqual(matched(['partner id', 'id', 'External ID'], options), ['partner_id', 'id', ''])
})

test('a link is said once: by its name, its external id or its number', () => {
  assert.deepEqual(['id', '.id', 'name', 'partner_id/id', 'line_ids/.id', 'line_ids/name'].map(rootOf), ['id', 'id', 'name', 'partner_id', 'line_ids', 'line_ids/name'])
  assert.deepEqual(matched(['Customer', 'partner_id/id', '.id', 'External ID'], options), ['partner_id', '', '.id', ''])
})

test('taking a change of many records back: only what is as it was left, and every one that can be', async () => {
  const held = new Map([[1, 'new'], [2, 'new'], [3, 'mine'], [4, 'new'], [5, 'new']])
  api.model = async (model, method, { each, domain }) => {
    if (method === 'search') {
      return { records: domain[0][2].filter((id) => held.has(id)).map((id) => ({ id, kind: held.get(id) })) }
    }
    if (each.some((one) => one.id === 4)) {
      throw new Error('no')
    }
    each.forEach((one) => held.set(one.id, one.values.kind))
    return {}
  }
  const before = new Map([1, 2, 3, 4, 5, 6].map((id) => [id, `old ${id}`]))
  assert.equal(await putBack('m', 'kind', before, 'new', (value) => value), 3) // 3 was changed since, 4 is refused, 6 is gone
  assert.deepEqual([...held], [[1, 'old 1'], [2, 'old 2'], [3, 'mine'], [4, 'new'], [5, 'old 5']])
})

test('samples are a few different things a column says', () => {
  assert.deepEqual(samplesOf([['a'], [' '], [], ['a '], ['b'], ['c'], ['d']], 0), ['a', 'b', 'c'])
  assert.deepEqual(samplesOf([[0], [' x']], 0), ['0', 'x'])
  assert.deepEqual(samplesOf([[0], [' x']], 0, 3, true), ['x'])
})

test('how a file writes days and numbers is seen from what it says', () => {
  const ways = (rows, usual = { dates: 'mdy', decimal: '.' }) => waysOf(rows, ['day', 'price', ''], options, usual)
  assert.deepEqual(ways([['2026-12-31', '1.5', '31/12/2026']]), { dates: 'iso', decimal: '.' })
  assert.deepEqual(ways([['1/2/26', '1'], ['31/12/2026', '1.234,50']]), { dates: 'dmy', decimal: ',' })
  assert.deepEqual(ways([['12/31/2026', '1,234']]), { dates: 'mdy', decimal: '.' })
  assert.deepEqual(ways([['1.2.2026', '2,5']]), { dates: 'mdy', decimal: ',' })
  assert.deepEqual(ways([['1.2.2026', '1,234.5']], { dates: 'dmy', decimal: ',' }), { dates: 'dmy', decimal: '.' })
  assert.deepEqual(ways([['', '']], { dates: 'dmy', decimal: ',' }), { dates: 'iso', decimal: ',' })
  assert.deepEqual(ways([['1/2/26', 1.5]], { dates: 'iso', decimal: ',' }), { dates: 'dmy', decimal: ',' }) // 1.5 is a number in the file itself: it says nothing of how texts are written
})

test('only the columns used are sent, and the bad lines come back whole with what was wrong', () => {
  const rows = [['a', 'x', '1'], ['b'], ['c', 'y', '3', 'z']]
  assert.deepEqual(usedOf(rows, ['name', '', 'price']), { columns: [0, 2], fields: ['name', 'price'], rows: [['a', '1'], ['b', ''], ['c', '3']] })
  assert.deepEqual(badLines(['N', 'X', 'P'], rows, [1, 2], [{ row: 2, message: 'no' }, { row: 2, message: 'never' }, { row: 1, message: 'well', warning: true }]), [
    ['N', 'X', 'P', '', 'Problem'],
    ['b', '', '', '', ''],
    ['c', 'y', '3', 'z', 'no; never'],
  ])
})

test('a file where very many lines failed still gives them back', () => {
  const rows = Array.from({ length: 200000 }, (_, at) => [at])
  const failed = rows.map((_, at) => at)
  assert.equal(badLines(['N'], rows, failed, []).length, 200001)
  assert.deepEqual(usedOf([[0, null]], ['a', 'b']).rows, [[0, '']])
})

test('a pivot table as rows: the groups across above, the rows set in', () => {
  const columns = [{ names: [], depth: 0 }, { names: ['2026'], depth: 1 }]
  const rows = [{ label: 'Total', depth: 0 }, { label: 'Ada', depth: 1 }]
  assert.deepEqual(pivotRows(rows, columns, [{ label: 'Count' }, { label: 'Price' }], (row, column, index) => (row.depth * 100) + (column.depth * 10) + index), [
    ['', 'Total', 'Total', '2026', '2026'],
    ['', 'Count', 'Price', 'Count', 'Price'],
    ['Total', 0, 1, 10, 11],
    ['  Ada', 100, 101, 110, 111],
  ])
})

test('the fields of a model are asked for once, until somebody else is at the screen', async () => {
  let asks = 0
  api.model = async () => ({ fields: [(asks += 1)] })
  await fieldsOf('a')
  assert.deepEqual(await fieldsOf('a'), [1])
  forgetFields()
  assert.deepEqual(await fieldsOf('a'), [2])
  api.model = async () => Promise.reject(new Error('no'))
  await assert.rejects(fieldsOf('b'))
  api.model = async () => ({ fields: [] })
  assert.deepEqual(await fieldsOf('b'), []) // a refusal is not kept
})

test('the name of a model is a field this person can search for text, or none', async () => {
  const said = { name_field: 'name', fields: [{ name: 'other', type: 'char', searchable: true }, { name: 'name', type: 'char', searchable: true }] }
  const nameWith = (changed) => {
    forgetFields()
    api.describe = async () => ({ ...said, ...changed })
    return nameFieldOf('a')
  }
  const only = (field) => ({ fields: [{ name: 'name', type: 'char', searchable: true, ...field }] })
  assert.deepEqual(await Promise.all([nameWith({}), nameWith(only({ type: 'text' }))]), ['name', 'name'])
  assert.deepEqual(await Promise.all([{ name_field: undefined }, only({ searchable: false }), only({ type: 'many2one' }), only({ name: 'x' })].map(nameWith)), ['', '', '', ''])
  api.model = async () => ({ fields: ['the fields'] })
  assert.deepEqual([await fieldsOf('a'), await nameFieldOf('a')], [['the fields'], ''], 'the two are kept apart')
})

// ---- the export dialog's own state ----------------------------------------------------------------

const dialogFile = new URL('../src/exchange/ExportDialog.vue', import.meta.url)
const exchangeFile = new URL('../src/shared/exchange.js', import.meta.url)

// onMounted is captured rather than registered so that a test can run the dialog's start itself.
const vueStub = moduleOf(
  [
    `export { computed, reactive, ref, watch, nextTick } from '${import.meta.resolve('vue')}'`,
    'export const mountedHooks = []',
    'export const onMounted = (run) => mountedHooks.push(run)',
    'export const onBeforeUnmount = () => {}',
  ].join('\n'),
)
const vueHooks = await import(vueStub)

// What the dialog asks of the server and of the screen's messages: set anew by each test.
const dialogHooks = {
  fieldsOf: async () => [],
  exportModel: async () => ({}),
  saveFile: () => {},
  lookAtJobs: () => {},
  notify: () => {},
}
globalThis.exportDialogTest = dialogHooks
const ExportDialog = await loadComponent(dialogFile, {
  vue: vueStub,
  '../server/api.js': moduleOf('export const api = { model: (...args) => globalThis.exportDialogTest.exportModel(...args) }'),
  '../shared/exchange.js': moduleOf(
    [
      `import { exportable } from '${exchangeFile.href}'`,
      'export { exportable }',
      'export const fieldsOf = (model) => globalThis.exportDialogTest.fieldsOf(model)',
      'export const saveFile = (file) => globalThis.exportDialogTest.saveFile(file)',
    ].join('\n'),
  ),
  '../jobs/jobs.js': moduleOf('export const EXPORT_AS_JOB = 20000\nexport const lookAtJobs = () => globalThis.exportDialogTest.lookAtJobs()'),
  '../shared/store.js': moduleOf(
    [
      'export async function attempt(work) {',
      '  try {',
      '    return await work()',
      '  } catch (problem) {',
      '    globalThis.exportDialogTest.notify(problem.message || String(problem))',
      '    return undefined',
      '  }',
      '}',
      'export const notify = (...args) => globalThis.exportDialogTest.notify(...args)',
    ].join('\n'),
  ),
})

const ORDER_FIELDS = [
  { name: 'amount', label: 'Amount', type: 'float' },
  { name: 'partner_id', label: 'Customer', type: 'many2one', model: 'res.partner' },
]
const PARTNER_FIELDS = [
  { name: 'name', label: 'Name', type: 'char' },
  { name: 'city', label: 'City', type: 'char' },
]

function deferred() {
  let resolve
  const promise = new Promise((done) => {
    resolve = done
  })
  return { promise, resolve }
}

function dialogWith(overrides = {}) {
  vueHooks.mountedHooks.length = 0
  const events = []
  const props = { model: 'sale.order', name: 'Sales', what: { domain: [] }, count: 2, start: [], ...overrides }
  const given = ExportDialog.setup(props, { emit: (...args) => events.push(args) })
  return {
    events,
    given,
    async mounted() {
      await inTurn(vueHooks.mountedHooks.splice(0), (run) => run())
    },
  }
}

function useDialogHooks(more = {}) {
  Object.assign(dialogHooks, {
    fieldsOf: async () => [],
    exportModel: async () => ({}),
    saveFile: () => {},
    lookAtJobs: () => {},
    notify: () => {},
    ...more,
  })
}

test('export dialog: a double-click loads a line once and leaves it open', async () => {
  const deeper = deferred()
  useDialogHooks({ fieldsOf: (model) => (model === 'res.partner' ? deeper.promise : Promise.resolve(ORDER_FIELDS)) })
  const { given, mounted } = dialogWith()
  await mounted()
  const line = given.shown.value.find((one) => one.model === 'res.partner')
  assert.ok(line)
  const first = given.toggle(line)
  const second = given.toggle(line)
  const wasOpen = line.open
  deeper.resolve(PARTNER_FIELDS)
  await Promise.all([first, second])
  assert.equal(wasOpen, true)
  assert.equal(line.open, true)
  assert.equal(given.shown.value.filter((one) => one.path.startsWith('partner_id/')).length, 4)
  assert.equal(new Set(given.shown.value.map((one) => one.path)).size, given.shown.value.length)
  await given.toggle(line)
  assert.equal(line.open, false)
  assert.equal(given.shown.value.some((one) => one.path.startsWith('partner_id/')), false)
  assert.equal(given.shown.value.length, 4)
  await given.toggle(line)
  assert.equal(line.open, true)
  assert.equal(given.shown.value.filter((one) => one.path.startsWith('partner_id/')).length, 4)
})

test('export dialog: a line whose fields did not load closes again and can be opened later', async () => {
  let failing = true
  const notes = []
  useDialogHooks({
    fieldsOf: (model) => (model === 'res.partner' ? (failing ? Promise.reject(new Error('no')) : Promise.resolve(PARTNER_FIELDS)) : Promise.resolve(ORDER_FIELDS)),
    notify: (text) => notes.push(text),
  })
  const { given, mounted } = dialogWith()
  await mounted()
  const line = given.shown.value.find((one) => one.model === 'res.partner')
  await given.toggle(line)
  assert.equal(line.open, false)
  assert.equal(given.shown.value.some((one) => one.path.startsWith('partner_id/')), false)
  assert.deepEqual(notes, ['no'])
  failing = false
  await given.toggle(line)
  assert.equal(line.open, true)
  assert.equal(given.shown.value.filter((one) => one.path.startsWith('partner_id/')).length, 4)
})

test('export dialog: a double-click while an export runs starts one export', async () => {
  const answer = deferred()
  let exports = 0
  let looks = 0
  const notes = []
  useDialogHooks({
    fieldsOf: () => Promise.resolve(ORDER_FIELDS),
    exportModel: (model, action) => {
      if (action === 'export') {
        exports += 1
        return answer.promise
      }
      return Promise.resolve({})
    },
    lookAtJobs: () => {
      looks += 1
    },
    notify: (text) => notes.push(text),
  })
  const { given, events, mounted } = dialogWith({ count: 20001, start: ['amount'] })
  await mounted()
  assert.deepEqual(given.chosen.map((one) => one.path), ['amount'])
  const first = given.save()
  const second = given.save()
  assert.equal(given.busy.value, true)
  answer.resolve({ later: true })
  await Promise.all([first, second])
  assert.equal(exports, 1)
  assert.equal(looks, 1)
  assert.equal(given.busy.value, false)
  assert.deepEqual(events, [['close']])
  assert.equal(notes.length, 1)
})
