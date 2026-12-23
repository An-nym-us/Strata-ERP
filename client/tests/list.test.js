// Unit tests of a list's screen: what is picked stays only while it is still in the result, an
// inline save reads the list's own page again, and the small widgets respect a readonly field or view.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { loadComponent, moduleOf } from './component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { computed, reactive } = await import('vue')
const { api } = await import('../src/server/api.js')
const { setFormats } = await import('../src/server/moments.js')
const { parseXml } = await import('../src/views/xml.js')
const { holds } = await import('../src/views/pyexpr.js')

setFormats({ tz: 'America/Chicago' })

// A window just large enough for the row editing's pointer listener and the widgets' popover.
const listeners = new Map()
globalThis.window = {
  location: { hash: '' },
  addEventListener: (type, handler) => listeners.set(type, [...(listeners.get(type) || []), handler]),
  removeEventListener: (type, handler) => listeners.set(type, (listeners.get(type) || []).filter((one) => one !== handler)),
}

const listFile = new URL('../src/lists/ListView.vue', import.meta.url)
const fieldValueFile = new URL('../src/fields/FieldValue.vue', import.meta.url)

// useSearch is the one part of the list that needs the router; the test gives it the state a
// route would and the list's own load/reload callback it would hand to live.js.
const searchStub = moduleOf("export function useSearch(props, load, following) { return globalThis.__listSearch(load, following) }")
const ListView = await loadComponent(listFile, { '../search/search.js': searchStub })
const FieldValue = await loadComponent(fieldValueFile)
const listSource = readFileSync(listFile, 'utf8')
const fieldValueSource = readFileSync(fieldValueFile, 'utf8')

const fields = {
  id: { name: 'id', label: 'ID', type: 'integer', sortable: true },
  name: { name: 'name', label: 'Name', type: 'char', required: true, sortable: true, searchable: true },
  active: { name: 'active', label: 'Active', type: 'boolean', sortable: true },
  amount: { name: 'amount', label: 'Amount', type: 'float', digits: 2, sortable: true },
  state: {
    name: 'state',
    label: 'State',
    type: 'selection',
    selection: [{ value: 'draft', label: 'Draft' }, { value: 'done', label: 'Done' }],
    sortable: true,
  },
  priority: {
    name: 'priority',
    label: 'Priority',
    type: 'selection',
    selection: [{ value: '0', label: 'Low' }, { value: '1', label: 'Normal' }, { value: '2', label: 'High' }],
  },
  color: { name: 'color', label: 'Colour', type: 'integer' },
}

const clone = (value) => JSON.parse(JSON.stringify(value))
const byName = (one, other) => String(one.name || '').localeCompare(String(other.name || ''))

// A list whose server is a small table in memory. It answers the list's search, count and
// read_group as the server does, and keeps what inline row edits write and create.
function listScreen({ rows, list = '<list editable="bottom"><field name="name"/><field name="active"/><field name="amount" sum="Sum"/></list>', domain = () => [], order = '', defaults = {}, may = { read: true, write: true, create: true, unlink: true } } = {}) {
  const table = rows.map((row) => ({ active: true, amount: 0, ...clone(row) }))
  const asks = []
  const calls = []
  const view = reactive({ text: '', filters: [], group: '', order, kind: 'list', chart: '', table: '', at: '', scale: '', tint: '', rows: '', within: '', withinName: '', custom: '', offset: 0, top: 0 })
  const matches = (record, conditions) => (conditions || []).every((item) => Array.isArray(item) && item.length === 3 && item[1] === '=' && record[item[0]] === item[2])
  const found = (where) => {
    const matching = table.filter((record) => matches(record, where))
    if (view.order) {
      const [name, direction] = view.order.split(' ')
      matching.sort((one, other) => (direction === 'desc' ? -1 : 1) * byName(one, other))
    }
    return matching
  }
  const totals = (body) => {
    const matching = found(body.domain)
    return body.aggregates.map((aggregate) => {
      if (aggregate === '__count') {
        return matching.length
      }
      const [name] = aggregate.split(':')
      return matching.reduce((sum, record) => sum + Number(record[name] || 0), 0)
    })
  }
  const ask = async (model, action, body) => {
    asks.push([action, clone(body)])
    if (action === 'search') {
      const matching = found(body.domain)
      const start = body.offset || 0
      return { records: clone(matching.slice(start, start + (body.limit || matching.length))), more: false }
    }
    if (action === 'count') {
      return { count: found(body.domain).length }
    }
    if (action === 'read_group') {
      return { groups: [totals(body)] }
    }
    throw new Error(`the list asked something else: ${action}`)
  }
  api.model = async (model, action, body) => {
    calls.push([action, clone(body)])
    if (action === 'default_get') {
      return { values: clone(defaults) }
    }
    if (action === 'write') {
      for (const record of table.filter((one) => body.ids.includes(one.id))) {
        Object.assign(record, clone(body.values))
      }
      return {}
    }
    if (action === 'create') {
      const id = Math.max(0, ...table.map((record) => record.id)) + 1
      table.push({ id, name: null, active: true, amount: 0, state: 'draft', priority: '0', color: 0, ...clone(defaults), ...clone(body.values) })
      return { id }
    }
    if (action === 'read') {
      return { records: clone(table.filter((record) => body.ids.includes(record.id))) }
    }
    if (action === 'search') {
      return ask(model, action, body)
    }
    if (action === 'count') {
      return ask(model, action, body)
    }
    if (action === 'read_group') {
      return ask(model, action, body)
    }
    throw new Error(`the list wrote something else: ${action}`)
  }
  globalThis.__listSearch = () => ({
    view,
    domain,
    grouping: computed(() => null),
    keep: () => {},
    open: async () => {},
    live: { begin: () => {}, ask, state: { lit: new Set() } },
  })
  const props = {
    action: { id: 1, active: 0, res_model: 'm', name: 'Records', names: { uid: 1 }, context: {} },
    screens: { fields, list: parseXml(list), may, actions: [] },
    trail: { action: 1, record: '', links: [], from: null },
    kind: 'list',
    crumbs: [],
  }
  const warn = console.warn
  console.warn = () => {}
  let given
  try {
    given = ListView.setup(props)
  } finally {
    console.warn = warn
  }
  const written = () => given.rows.value.filter((one) => one.kind === 'record' && one.record).map((one) => one.record)
  const searches = () => asks.filter(([action]) => action === 'search').length
  return { given, table, asks, calls, view, written, searches, ask }
}

// Waits for the list's own reading of its page to come back, without leaning on a timed promise:
// the work is short and nothing here waits on anything but the microtasks and one tick.
async function until(check) {
  for (let at = 0; at < 100; at += 1) {
    if (check()) {
      return
    }
    await new Promise((done) => setTimeout(done, 1))
  }
  assert.fail('the list did not reload')
}

test('a quiet reload keeps picked rows that are still there and drops those that left', async () => {
  const { given, table, written } = listScreen({ rows: [{ id: 1, name: 'One' }, { id: 2, name: 'Two' }] })
  await given.load()
  assert.deepEqual(written().map((one) => one.id), [1, 2])
  given.toggle(1)
  given.toggle(2)
  assert.deepEqual([...given.selected], [1, 2])
  table.splice(0, 1) // someone else archived or deleted One
  await given.load(true)
  assert.deepEqual(written().map((one) => one.id), [2])
  assert.deepEqual([...given.selected], [2])
  assert.equal(given.counted.count, 1)
})

test('a non-quiet reload clears the pick', async () => {
  const { given } = listScreen({ rows: [{ id: 1, name: 'One' }, { id: 2, name: 'Two' }] })
  await given.load()
  given.toggle(1)
  given.toggle(2)
  await given.load()
  assert.equal(given.selected.size, 0)
})

test('an inline edit reloads the same page, so a row that stops matching leaves and the totals follow', async () => {
  const { given, written, searches } = listScreen({
    rows: [{ id: 1, name: 'Alpha', active: true, amount: 1 }, { id: 2, name: 'Beta', active: true, amount: 2 }],
    domain: () => [['active', '=', true]],
  })
  await given.load()
  assert.deepEqual(written().map((one) => one.name), ['Alpha', 'Beta'])
  const before = searches()
  await given.editing.edit(written()[0])
  given.editing.set('name', 'Zulu')
  given.editing.set('active', false)
  assert.equal(await given.editing.leave(), true)
  await until(() => searches() > before && given.data.parts.length && written().length === 1)
  assert.deepEqual(written().map((one) => one.name), ['Beta'])
  assert.equal(given.counted.count, 1)
  await until(() => given.data.sums.amount === 2)
  assert.equal(given.data.sums.amount, 2)
})

test('an inline edit reloads the page in the active order', async () => {
  const { given, written, searches, view } = listScreen({
    rows: [{ id: 1, name: 'Alpha', amount: 1 }, { id: 2, name: 'Beta', amount: 2 }],
    order: 'name',
  })
  await given.load()
  assert.equal(view.order, 'name')
  const before = searches()
  await given.editing.edit(written()[0])
  given.editing.set('name', 'Zulu')
  assert.equal(await given.editing.leave(), true)
  await until(() => searches() > before && written()[0]?.name === 'Beta')
  assert.deepEqual(written().map((one) => one.name), ['Beta', 'Zulu'])
})

test('an inline create reloads the page, so a new row outside the filter adds neither row nor count', async () => {
  const { given, written, searches } = listScreen({
    rows: [{ id: 1, name: 'Alpha', active: true, amount: 1 }, { id: 2, name: 'Beta', active: true, amount: 2 }],
    domain: () => [['active', '=', true]],
    defaults: { active: false },
  })
  await given.load()
  const before = searches()
  await given.editing.add()
  given.editing.set('name', 'Aardvark')
  given.editing.set('amount', 5)
  assert.equal(await given.editing.leave(), true)
  await until(() => searches() > before && given.data.sums.amount === 3)
  assert.deepEqual(written().map((one) => one.name), ['Alpha', 'Beta'])
  assert.equal(given.counted.count, 2)
  assert.equal(given.data.sums.amount, 3)
})

test('an inline create reloads the page, so a matching new row is in order and counted', async () => {
  const { given, written, searches } = listScreen({
    rows: [{ id: 1, name: 'Alpha', active: true, amount: 1 }, { id: 2, name: 'Beta', active: true, amount: 2 }],
    domain: () => [['active', '=', true]],
    order: 'name',
  })
  await given.load()
  const before = searches()
  await given.editing.add()
  given.editing.set('name', 'Aardvark')
  given.editing.set('amount', 7)
  assert.equal(await given.editing.leave(), true)
  await until(() => searches() > before && written()[0]?.name === 'Aardvark')
  assert.deepEqual(written().map((one) => one.name), ['Aardvark', 'Alpha', 'Beta'])
  assert.equal(given.counted.count, 3)
  await until(() => given.data.sums.amount === 10)
  assert.equal(given.data.sums.amount, 10)
})

test('a value changed in the table says what it showed, and a clash reads the record again', async () => {
  const { given, table, calls, written } = listScreen({
    rows: [{ id: 1, name: 'One', active: true, amount: 1, priority: '0', color: 0 }],
    list: '<list><field name="name"/><field name="active"/><field name="amount"/></list>',
  })
  await given.load()
  const actual = api.model
  const actualSetTimeout = globalThis.setTimeout
  globalThis.setTimeout = () => 0
  let sentWrite
  api.model = async (model, action, body) => {
    if (action === 'write' && body.was) {
      sentWrite = structuredClone(body)
      table[0].name = 'Theirs'
      throw Object.assign(new Error('Somebody else saved this record since it was shown here.'), {
        kind: 'ChangedMeanwhile',
        details: { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } },
      })
    }
    return actual(model, action, body)
  }
  try {
    const record = written()[0]
    await given.change(record, { name: 'name' }, 'Mine')
    assert.deepEqual(sentWrite, { ids: [1], values: { name: 'Mine' }, was: { name: 'One' } })
    assert.equal(record.name, 'Theirs', 'the row shows what the server has now')
    assert.ok(calls.some(([action, body]) => action === 'read' && body.ids[0] === 1))
  } finally {
    globalThis.setTimeout = actualSetTimeout
    api.model = actual
  }
})

// The widgets FieldValue lets a person change in place: stars, a state list and the colour swatches.
function valueWith(props) {
  const events = []
  const warn = console.warn
  console.warn = () => {}
  try {
    const given = FieldValue.setup({ field: fields.priority, attrs: {}, value: '0', record: {}, may: true, ...props }, { emit: (name, value) => events.push([name, value]) })
    return { given, events }
  } finally {
    console.warn = warn
  }
}

test('a priority widget changes only what is neither readonly in the field nor in the view', () => {
  const free = valueWith({})
  free.given.star(0)
  assert.deepEqual(free.events, [['change', '1']])
  const fieldReadonly = valueWith({ field: { ...fields.priority, readonly: true } })
  fieldReadonly.given.star(0)
  assert.deepEqual(fieldReadonly.events, [])
  assert.equal(fieldReadonly.given.canChange.value, false)
  const viewReadonly = valueWith({ attrs: { readonly: "state == 'done'" }, record: { state: 'done' } })
  viewReadonly.given.star(0)
  assert.deepEqual(viewReadonly.events, [])
  const viewEditable = valueWith({ attrs: { readonly: "state == 'done'" }, record: { state: 'draft' } })
  viewEditable.given.star(0)
  assert.deepEqual(viewEditable.events, [['change', '1']])
  assert.equal(holds("state == 'done'", { state: 'draft' }), false)
})

test('a state widget opens, closes and changes only while it may be changed', () => {
  const free = valueWith({ field: fields.state, attrs: { widget: 'state_selection' }, value: 'draft' })
  free.given.toggle()
  assert.equal(free.given.open.value, true)
  free.given.set('done')
  assert.equal(free.given.open.value, false)
  assert.deepEqual(free.events, [['change', 'done']])
  const nowReadonly = valueWith({ field: { ...fields.state, readonly: true }, attrs: { widget: 'state_selection' }, value: 'draft' })
  nowReadonly.given.toggle()
  assert.equal(nowReadonly.given.open.value, false)
  nowReadonly.given.set('done')
  assert.deepEqual(nowReadonly.events, [])
})

test('a colour widget sets a colour only while it may be changed', () => {
  const free = valueWith({ field: fields.color, attrs: { widget: 'kanban_color_picker' }, value: 0 })
  free.given.set(3)
  assert.deepEqual(free.events, [['change', 3]])
  const viewReadonly = valueWith({ field: fields.color, attrs: { widget: 'kanban_color_picker', readonly: '1' }, value: 0 })
  viewReadonly.given.set(3)
  assert.deepEqual(viewReadonly.events, [])
  assert.equal(viewReadonly.given.canChange.value, false)
  const noRight = valueWith({ field: fields.color, attrs: { widget: 'kanban_color_picker' }, value: 0, may: false })
  noRight.given.set(3)
  assert.deepEqual(noRight.events, [])
})

test('the list passes each field its column attributes, and the widgets bind their enabled state to canChange', () => {
  assert.match(listSource, /:attrs="column\.node\.attrs"/)
  assert.doesNotMatch(fieldValueSource, /:disabled="!may"/)
  assert.match(fieldValueSource, /:disabled="!canChange"/)
  assert.match(fieldValueSource, /:class="\{ may: canChange \}"/)
})
