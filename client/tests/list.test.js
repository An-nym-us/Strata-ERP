// Unit tests of a list's screen: what is picked stays only while it is still in the result, an
// inline save reads the list's own page again, and the small widgets respect a readonly field or view.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { loadComponent, moduleOf, sourceOf } from './component.js'
import { rememberValues, waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { computed, reactive, ref } = await import('vue')
const { api } = await import('../src/server/api.js')
const { setFormats } = await import('../src/server/moments.js')
const { parseXml } = await import('../src/views/xml.js')
const { holds } = await import('../src/views/pyexpr.js')
const { device } = await import('../src/shared/device.js')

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
const searchStub = moduleOf("export function useSearch() { return globalThis.__listSearch() }")
const ListView = await loadComponent(listFile, { '../search/search.js': searchStub })
const FieldValue = await loadComponent(fieldValueFile)
const listSource = sourceOf(listFile)
const fieldValueSource = sourceOf(fieldValueFile)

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
function listScreen({ rows, list = '<list editable="bottom"><field name="name"/><field name="active"/><field name="amount" sum="Sum"/></list>', domain = () => [], order = '', defaults = {}, may = { read: true, write: true, create: true, unlink: true }, answer = null, grouping = null, groups = null } = {}) {
  const table = rows.map((row) => ({ active: true, amount: 0, ...clone(row) }))
  const asks = []
  const calls = []
  const view = reactive({ text: '', filters: [], group: '', order, kind: 'list', chart: '', table: '', at: '', scale: '', tint: '', rows: '', within: '', withinName: '', custom: '', offset: 0, top: 0 })
  const matches = (record, conditions) => (conditions || []).every((item) => Array.isArray(item) && item.length === 3 && item[1] === '=' && record[item[0]] === item[2])
  const found = (where) => {
    const matching = table.filter((record) => matches(record, where))
    if (view.order) {
      const [, direction] = view.order.split(' ')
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
      return { groups: body.groupby && body.groupby.length ? await groups(body.groupby[0]) : [totals(body)] }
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
    if (action === 'exists') {
      return { ids: body.ids }
    }
    if (action.startsWith('call/')) {
      return { result: answer }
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
  const props = {
    action: { id: 1, active: 0, res_model: 'm', name: 'Records', names: { uid: 1 }, context: {} },
    screens: { fields, list: parseXml(list), may, actions: [] },
    trail: { action: 1, record: '', links: [], from: null },
    kind: 'list',
    crumbs: [],
  }
  globalThis.__listSearch = () => ({
    typing: { words: () => [] },
    view,
    domain,
    fields,
    facets: computed(() => []),
    grouping: computed(() => (grouping ? grouping.value : null)),
    groupings: computed(() => (grouping ? [grouping.value].flat() : [])),
    keep: () => {},
    follow: () => {},
    open: async () => {},
    orderBy: (chosen) => (view.order = chosen),
    opening: (id, reload) => ({ trail: props.trail, id, query: {}, reload }),
    live: { begin: () => {}, ask, state: { lit: new Set() } },
  })
  const {warn} = console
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

test('what is picked while another search is being read stays picked only where the new list has it', async () => {
  let asked = () => {}
  const domain = () => {
    asked()
    return []
  }
  const { given, table } = listScreen({ rows: [{ id: 1, name: 'One' }, { id: 2, name: 'Two' }], domain })
  await given.load()
  asked = () => { // the lines of before are on the screen until the new ones are answered
    asked = () => {}
    given.toggle(1)
    given.toggle(2)
    table.splice(0, 1)
  }
  await given.load()
  assert.deepEqual([...given.selected], [2])
})

test('a group is opened by what it is a group of, also when the list is to be grouped by another field already', async () => {
  const grouping = ref({ field: 'state', by: '' })
  let answered = () => {}
  const later = new Promise((done) => {
    answered = done
  })
  const groups = (field) => (field === 'state' ? [['draft', 2, 0], ['done', 1, 0]] : later)
  const { given, asks } = listScreen({ rows: [{ id: 1, name: 'One', state: 'draft' }, { id: 2, name: 'Two', state: 'draft' }, { id: 3, name: 'Three', state: 'done' }], grouping, groups })
  await given.load()
  const [draft] = given.data.parts
  assert.deepEqual([draft.group.label, draft.group.count], ['Draft', 2])
  grouping.value = { field: 'priority', by: '' }
  const reading = given.load()
  await given.toggleGroup(draft)
  assert.deepEqual(asks.findLast(([action]) => action === 'search')[1].domain, [['state', '=', 'draft']])
  assert.equal(draft.stretch.total, 2)
  answered([['1', 3, 0]])
  await reading
  assert.deepEqual(given.data.parts.map((part) => [part.group.label, part.group.count]), [['Normal', 3]])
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
  await waitUntil(() => searches() > before && given.data.parts.length && written().length === 1)
  assert.deepEqual(written().map((one) => one.name), ['Beta'])
  assert.equal(given.counted.count, 1)
  await waitUntil(() => given.data.sums.amount === 2)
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
  await waitUntil(() => searches() > before && written()[0]?.name === 'Beta')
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
  await waitUntil(() => searches() > before && given.data.sums.amount === 3)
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
  await waitUntil(() => searches() > before && written()[0]?.name === 'Aardvark')
  assert.deepEqual(written().map((one) => one.name), ['Aardvark', 'Alpha', 'Beta'])
  assert.equal(given.counted.count, 3)
  await waitUntil(() => given.data.sums.amount === 10)
  assert.equal(given.data.sums.amount, 10)
})

test('a value changed in the table says what it showed, and a clash reads the record again', async () => {
  const { given, table, calls, written } = listScreen({
    rows: [{ id: 1, name: 'One', active: true, amount: 1, priority: '0', color: 0 }],
    list: '<list><field name="name"/><field name="active"/><field name="amount"/></list>',
  })
  await given.load()
  const putBack = rememberValues(api, 'model')
  const putBackTimer = rememberValues(globalThis, 'setTimeout')
  const actual = api.model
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
    const [record] = written()
    await given.change(record, { name: 'name' }, 'Mine')
    assert.deepEqual(sentWrite, { ids: [1], values: { name: 'Mine' }, was: { name: 'One' } })
    assert.equal(record.name, 'Theirs', 'the row shows what the server has now')
    assert.ok(calls.some(([action, body]) => action === 'read' && body.ids[0] === 1))
  } finally {
    putBackTimer()
    putBack()
  }
})

// The widgets FieldValue lets a person change in place: stars, a state list and the colour swatches.
function valueWith(props) {
  const events = []
  const {warn} = console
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
  assert.deepEqual(free.events, [['edit', '1']])
  const fieldReadonly = valueWith({ field: { ...fields.priority, readonly: true } })
  fieldReadonly.given.star(0)
  assert.deepEqual(fieldReadonly.events, [])
  assert.equal(fieldReadonly.given.canChange.value, false)
  const viewReadonly = valueWith({ attrs: { readonly: "state == 'done'" }, record: { state: 'done' } })
  viewReadonly.given.star(0)
  assert.deepEqual(viewReadonly.events, [])
  const viewEditable = valueWith({ attrs: { readonly: "state == 'done'" }, record: { state: 'draft' } })
  viewEditable.given.star(0)
  assert.deepEqual(viewEditable.events, [['edit', '1']])
  assert.equal(holds("state == 'done'", { state: 'draft' }), false)
})

test('a state widget opens, closes and changes only while it may be changed', () => {
  const free = valueWith({ field: fields.state, attrs: { widget: 'state_selection' }, value: 'draft' })
  free.given.toggle()
  assert.equal(free.given.open.value, true)
  free.given.set('done')
  assert.equal(free.given.open.value, false)
  assert.deepEqual(free.events, [['edit', 'done']])
  const nowReadonly = valueWith({ field: { ...fields.state, readonly: true }, attrs: { widget: 'state_selection' }, value: 'draft' })
  nowReadonly.given.toggle()
  assert.equal(nowReadonly.given.open.value, false)
  nowReadonly.given.set('done')
  assert.deepEqual(nowReadonly.events, [])
})

test('a colour widget sets a colour only while it may be changed', () => {
  const free = valueWith({ field: fields.color, attrs: { widget: 'kanban_color_picker' }, value: 0 })
  free.given.set(3)
  assert.deepEqual(free.events, [['edit', 3]])
  const viewReadonly = valueWith({ field: fields.color, attrs: { widget: 'kanban_color_picker', readonly: '1' }, value: 0 })
  viewReadonly.given.set(3)
  assert.deepEqual(viewReadonly.events, [])
  assert.equal(viewReadonly.given.canChange.value, false)
  const noRight = valueWith({ field: fields.color, attrs: { widget: 'kanban_color_picker' }, value: 0, may: false })
  noRight.given.set(3)
  assert.deepEqual(noRight.events, [])
})

test('the list passes each field its column attributes, and the widgets bind their enabled state to canChange', () => {
  assert.match(listSource, /:attrs="column\.node\.attrs"/u)
  assert.doesNotMatch(fieldValueSource, /:disabled="!may"/u)
  assert.match(fieldValueSource, /:disabled="!canChange"/u)
  assert.match(fieldValueSource, /:class="\{ may: canChange \}"/u)
})

test('a button for the rows picked follows what its method said: read again, or an action opened from the one row', async () => {
  const list = '<list><header><button name="pack" type="object" string="Pack"/></header><field name="name"/></list>'
  const press = async (answer, ids) => {
    const { given, calls, searches } = listScreen({ rows: [{ id: 1, name: 'One' }, { id: 2, name: 'Two' }], list, answer })
    await given.load()
    ids.forEach((id) => given.toggle(id))
    const before = searches()
    globalThis.location = { hash: '' }
    assert.deepEqual([given.own.map((node) => node.attrs.string), given.acts.value.some((one) => one.label === 'Pack')], [['Pack'], false]) // beside the title, so not in the gear as well
    await given.pressOwn(given.own[0])
    assert.deepEqual(calls.filter(([action]) => action.startsWith('call/')), [['call/pack', { ids }]])
    return { hash: globalThis.location.hash, readAgain: searches() > before }
  }
  assert.deepEqual(await press(null, [1, 2]), { hash: '', readAgain: true })
  const action = { type: 'ir.actions.act_window', id: 9, name: 'Packs', res_model: 'pack', view_mode: ['list'], views: [], target: 'current' }
  assert.equal((await press(action, [2])).hash, '#/a/1/2/t/9?b=') // under the row it was for
  assert.equal((await press(action, [1, 2])).hash, '#/a/9') // of several there is none
})

test('a kept action stands in the bar before anything is picked, and in a row a button is for that record alone', async () => {
  const list = '<list><header><button name="ir.actions.server,12" type="action" string="Remind"/><button name="pack" type="object" string="Pack"/></header><field name="name"/><button name="begin" type="object" string="Begin"/></list>'
  const { given, calls, searches } = listScreen({ rows: [{ id: 1, name: 'One' }, { id: 2, name: 'Two' }], list })
  await given.load()
  const inBar = () => given.inBar.value.map((node) => node.attrs.string)
  assert.deepEqual([inBar(), given.cells.value.map(({ column, buttons }) => (column ? column.name : buttons.length))], [['Remind'], ['name', 1]])
  given.toggle(1)
  assert.deepEqual(inBar(), ['Remind', 'Pack'])
  const before = searches()
  await given.pressRow(given.rowButtons[0], given.rows.value[1].record)
  assert.deepEqual(calls.filter(([action]) => action.startsWith('call/')), [['call/begin', { ids: [2] }]])
  assert.ok(searches() > before, 'the list is read again')
})

test('on a phone the list\'s own buttons stand in the gear, first', () => {
  device.phone = true
  const { given } = listScreen({ rows: [{ id: 1, name: 'One' }], list: '<list><header><button name="pack" type="object" string="Pack"/></header><field name="name"/></list>' })
  assert.equal(given.acts.value[0].label, 'Pack')
  device.phone = false
  assert.equal(given.acts.value.some((one) => one.label === 'Pack'), false)
})

test('a list stands in the order its view says until a heading is pressed, and comes back to it', async () => {
  const orders = []
  const { given, asks, view } = listScreen({ rows: [{ id: 1, name: 'One' }], list: '<list default_order="amount desc, name"><field name="name"/><field name="amount"/></list>' })
  const asked = async () => {
    await given.load()
    orders.push(asks.findLast(([action]) => action === 'search')[1].order)
    return given.columns.map((column) => given.sortMark(column))
  }
  const press = (name) => given.sortBy(given.columns.find((column) => column.name === name))
  assert.deepEqual(await asked(), ['', ' ▼'])
  press('name')
  assert.deepEqual(await asked(), [' ▲', ''])
  press('name')
  assert.deepEqual(await asked(), [' ▼', ''])
  press('name') // the third press: what the view says stands again
  assert.deepEqual([await asked(), view.order], [['', ' ▼'], ''])
  press('amount') // down already: up is next, and is not taken for the list's own
  assert.deepEqual(await asked(), ['', ' ▲'])
  assert.deepEqual(orders, ['amount desc, name', 'name', 'name desc', 'amount desc, name', 'amount'])
  const plain = listScreen({ rows: [{ id: 1, name: 'One' }], list: '<list><field name="name"/></list>' })
  await plain.given.load()
  assert.equal(plain.asks.find(([action]) => action === 'search')[1].order, undefined)
})

test('totals are asked from the server as the view names them, each with its words, and only of numbers', async () => {
  const { given, asks } = listScreen({ rows: [{ id: 1, name: 'One', amount: 3 }], list: '<list><field name="name" sum="No"/><field name="amount" sum="Total"/><field name="color" avg="On average" width="90"/></list>' })
  await given.load()
  await waitUntil(() => given.data.sums.amount === 3)
  assert.deepEqual(asks.find(([action]) => action === 'read_group')[1].aggregates, ['amount:sum', 'color:avg'])
  assert.deepEqual(given.columns.slice(1).map(given.wordsOfTotal), ['Total', 'On average'])
  assert.deepEqual(given.columns.map(given.widthOf), [null, null, { width: '90px', minWidth: '90px' }])
})

test('Duplicate is offered for the records picked, but where the view leaves it out', async () => {
  const offers = async (said) => {
    const { given } = listScreen({ rows: [{ id: 1, name: 'One' }], list: `<list ${said}><field name="name"/></list>` })
    await given.load()
    given.toggle(1)
    return given.acts.value.map((one) => one.label).filter((label) => ['Duplicate', 'Archive'].includes(label))
  }
  assert.deepEqual(await offers(''), ['Duplicate', 'Archive'])
  assert.deepEqual(await offers('duplicate="0"'), ['Archive'])
  assert.deepEqual(await offers('create="0"'), ['Archive'])
})

test('a list draws the columns ticked and reads what a cell\'s condition names', async () => {
  const { given, asks } = listScreen({ rows: [{ id: 1, name: 'One', state: 'draft' }], list: `<list><field name="name"/><field name="amount" optional="hide" invisible="state == 'draft'"/><field name="state" column_invisible="1"/></list>` })
  await given.load()
  assert.deepEqual(asks.find(([action]) => action === 'search')[1].fields, ['name', 'amount', 'state'])
  assert.deepEqual(given.inTable.value.map((column) => column.name), ['name'])
  given.toggleColumn('amount')
  assert.deepEqual(given.inTable.value.map((column) => column.name), ['name', 'amount'])
  assert.equal(given.isCellEmpty(given.inTable.value[1], given.rows.value[0].record), true)
})

test('rows have grips only for whoever may change them, in the order of the grip\'s number', async () => {
  const ranked = { rows: [{ id: 1, name: 'One', amount: 1 }], list: '<list><field name="amount" widget="handle"/><field name="name"/></list>' }
  const { given, view } = listScreen(ranked)
  await given.load()
  assert.deepEqual([given.ordered.value, given.inTable.value.map((column) => column.name)], [true, ['name']])
  view.order = 'name'
  assert.equal(given.ordered.value, false)
  view.order = 'amount'
  assert.equal(given.ordered.value, true)
  assert.equal(listScreen({ ...ranked, may: { read: true } }).given.ordered.value, false)
  assert.equal(listScreen({ rows: ranked.rows, list: '<list><field name="name"/></list>' }).given.ordered.value, false)
  assert.equal(listScreen({ ...ranked, grouping: { value: { name: 'name' } } }).given.ordered.value, false)
})
