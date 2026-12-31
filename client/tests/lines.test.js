// Unit tests of the lines of a record inside its form: what a new one starts with, what the model answers to what is typed
// in one before anything is saved, the columns that follow the record's own values, and the buttons for the lines ticked.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { h, nextTick, reactive } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')
const { device } = await import('../src/shared/device.js')
const { state } = await import('../src/shared/store.js')
const { parseXml } = await import('../src/views/xml.js')

const X2manyList = await partOf('../src/fields/X2manyList.vue')
const X2manyRow = await partOf('../src/fields/X2manyRow.vue')
const CardTotals = await partOf('../src/lists/CardTotals.vue')
const FieldWidget = await partOf('../src/fields/FieldWidget.vue')

const FIELDS = [
  { name: 'order_id', label: 'Order', type: 'many2one', model: 'order' },
  { name: 'product_id', label: 'Product', type: 'many2one', model: 'product' },
  { name: 'unit', label: 'Unit', type: 'char' },
  { name: 'done', label: 'Done', type: 'float' },
  { name: 'tag_ids', label: 'Tags', type: 'many2many', model: 'tag' },
]
const FIELD = { name: 'line_ids', type: 'one2many', model: 'line', inverse: 'order_id' }
const LIST = '<list editable="bottom"><field name="order_id"/><field name="product_id"/><field name="unit" readonly="parent.state == \'done\'"/><field name="done" column_invisible="parent.state == \'draft\'"/><field name="tag_ids"/></list>'

// The components drawn for the lines, in order.
function rowsOf(vnode, found = []) {
  if (vnode && vnode.component) {
    if (vnode.component.type === X2manyRow) {
      found.push(vnode.component)
    } else {
      rowsOf(vnode.component.subTree, found)
    }
  }
  for (const child of Array.isArray(vnode && vnode.children) ? vnode.children : []) {
    rowsOf(child, found)
  }
  return found
}

// A record's form with `lines`, saved ones, in the field line_ids; `onchange`: what the model answers to a line; `held`
// gives the saved ones when it likes, and nothing is waited for.
let mounted = null
let models = 0
async function lines({ list = LIST, attrs = '', values = {}, id = 7, saved = [], onchange = () => ({ value: {} }), defaults = {}, fields = FIELDS, held = null } = {}) {
  const asked = []
  const pressed = []
  api.model = async (model, action, body) => {
    asked.push([action, structuredClone(body)])
    const answers = {
      get_views: () => ({ fields, may: { create: true, write: true, unlink: true }, views: { list: { id: 1, arch: '<list/>' } } }),
      default_get: () => ({ values: { ...defaults } }),
      onchange: () => onchange(body),
    }
    return answers[action]()
  }
  const node = parseXml(`<field name="line_ids" ${attrs}>${list}</field>`)
  const field = { ...FIELD, model: `line${(models += 1)}` } // views are kept by model
  const form = reactive({
    model: 'order',
    fields: { line_ids: field },
    values: { state: 'draft', partner_id: { id: 4, name: 'Ada' }, line_ids: saved.map((line) => line.id), ...values },
    id,
    lines: {},
    lineFields: {},
    lineLists: {},
    lacking: null,
    waits: new Set(),
    touched: 0,
    busy: false,
    openLink: () => {},
    async ask(model, action, body) {
      asked.push([action, body])
      const records = saved.map((line) => ({ ...line }))
      return { records: held ? await held(records) : records }
    },
    pressLines: (button, model, ids) => pressed.push([button.attrs.name, model, ids]),
  })
  const app = createApp({ setup: () => () => h(X2manyList, { node, field, readonly: false }) })
  app.provide('form', form)
  app.config.globalProperties.t = (text, ...parts) => text.replace('{0}', parts[0])
  app.component('X2manyRow', X2manyRow)
  app.component('CardTotals', CardTotals)
  app.component('FieldWidget', FieldWidget)
  app.component('FieldCard', (props, { slots }) => h('th', slots.default()))
  app.component('Many2oneField', (props) => h('i', String(props.modelValue ? props.modelValue.id || props.modelValue : '-')))
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  mounted = app
  const screen = app._instance.subTree.component.setupState
  await waitUntil(() => held || screen.state.ready)
  assert.deepEqual(problems(), [])
  const row = (at) => rowsOf(app._instance.subTree)[at].provides.form
  return { form, screen, asked, pressed, field, row, heads: () => screen.columns.map((column) => column.name), said: () => textOf(root).replace(/\s+/gu, ' ').trim(), did: (action) => asked.filter(([name]) => name === action).map(([, body]) => body) }
}

afterEach(() => {
  mounted?.unmount()
  device.phone = false
  mounted = null
  state.message = null
  state.question = null
  state.currencies = {} // not before the form is gone, which would ask for them again
})

test('a new line starts with what the model gives and what the field\'s context says of the record', async () => {
  const { form, screen, did } = await lines({ attrs: `context="{'default_product_id': partner_id, 'default_order_id': id, 'kind': state}"`, defaults: { unit: 'kg', product_id: { id: 4, name: 'Four' } } })
  await screen.add()
  const context = { default_product_id: 4, default_order_id: 7, kind: 'draft' }
  assert.deepEqual(did('default_get'), [{ context }])
  assert.deepEqual({ ...form.lines.line_ids[0].values }, { order_id: 7, product_id: 4, unit: 'kg', done: null, tag_ids: [] })
  assert.equal(form.touched, 1)
})

test('the context of a new line asks a field called uid before who is signed in', async () => {
  const { screen, did } = await lines({ attrs: `context="{'default_unit': uid}"`, values: { uid: 9 } })
  await screen.add()
  assert.deepEqual(did('default_get'), [{ context: { default_unit: 9 } }])
})

test('how many lines are left out is said again when somebody comes back to the tab they are in', async () => {
  const saved = Array.from({ length: 203 }, (_one, at) => ({ id: at + 1 }))
  const { form, screen, field, said } = await lines({ saved })
  assert.deepEqual([screen.state.hiddenCount, form.lines.line_ids.length], [3, 203]) // the pretended server gives them all
  assert.match(said(), /\+ 3$|\+ 3 /u)
  mounted.unmount()
  const again = createApp({ setup: () => () => h(X2manyList, { node: parseXml(`<field name="line_ids">${LIST}</field>`), field, readonly: true }) })
  again.provide('form', form)
  again.config.globalProperties.t = (text) => text
  mounted = again
  again.mount({})
  const back = again._instance.subTree.component.setupState
  await waitUntil(() => back.state.ready)
  assert.equal(back.state.hiddenCount, 3)
})

test('a line or the lines that come after the form was read again touch nothing of what it shows now', async () => {
  const { form, screen } = await lines()
  const [adding, before] = [screen.add(), form.lines]
  form.lines = { line_ids: [] }
  await adding
  assert.deepEqual([form.lines, before, form.touched], [{ line_ids: [] }, { line_ids: [] }, 0])

  let answer = null
  const again = await lines({ saved: [{ id: 5, unit: 'kg' }], held: (records) => new Promise((done) => {
    answer = () => done(records)
  }) })
  await waitUntil(() => answer)
  const typed = { key: -1, id: 0, values: { unit: 'g', tag_ids: [] }, original: {}, removed: false }
  again.form.lines = { line_ids: [typed] }
  answer()
  await waitUntil(() => again.screen.state.ready)
  assert.deepEqual(again.form.lines, { line_ids: [typed] })
})

test('on a phone a line just made opens its sheet once, and not again when the lines are drawn anew', async () => {
  device.phone = true
  const { screen } = await lines()
  await screen.add()
  await waitUntil(() => rowsOf(mounted._instance.subTree).length === 1)
  const [made] = rowsOf(mounted._instance.subTree)
  assert.equal(made.setupState.typing, true)
  screen.state.ready = false
  await nextTick()
  screen.state.ready = true
  await nextTick()
  const [again] = rowsOf(mounted._instance.subTree)
  assert.notEqual(again, made)
  assert.equal(again.setupState.typing, false)
  await screen.add()
  await waitUntil(() => rowsOf(mounted._instance.subTree).length === 2)
  assert.deepEqual([screen.state.added, rowsOf(mounted._instance.subTree)[1].setupState.typing], [0, true])
})

test('a new line is answered by the model as it opens, and what it warns of is said', async () => {
  const { form, screen } = await lines({ defaults: { unit: 'kg' }, onchange: () => ({ value: { done: 3 }, warning: { title: 'Careful', message: 'Heavy', type: 'dialog' } }) })
  await screen.add()
  assert.deepEqual([form.lines.line_ids[0].values.unit, form.lines.line_ids[0].values.done, state.question.text], ['kg', 3, 'Heavy'])
})

test('a context that names what the record does not have gives nothing, and the line is made all the same', async () => {
  const { form, screen, did } = await lines({ attrs: `context="{'default_unit': no_such}"` })
  await screen.add()
  assert.deepEqual(did('default_get'), [{ context: {} }])
  assert.equal(form.lines.line_ids[0].values.unit, null)
})

test('what is typed in a line is answered by the model before anything is saved, and saving waits for it', async () => {
  const { form, screen, row, did } = await lines({
    attrs: `context="{'default_unit': 'box'}"`,
    onchange: (body) => (body.field ? { value: body.field === 'product_id' ? { unit: 'kg', done: 2, unknown: 1 } : {}, warning: { title: 'Careful', message: 'Heavy', type: 'dialog' } } : {}),
  })
  await screen.add()
  await nextTick()
  row(0).setValue('product_id', { id: 9, name: 'Sand' })
  const answered = row(0).commit('product_id')
  assert.equal(form.waits.size, 1) // what saving waits for
  const [settled] = form.waits
  await settled()
  assert.equal(row(0).values.unit, 'kg') // set by the time saving goes on
  await answered
  assert.equal(form.waits.size, 0)
  const context = { default_unit: 'box' }
  assert.deepEqual(did('onchange'), [{ values: { order_id: 7, unit: 'box' }, context }, { values: { order_id: 7, product_id: 9, unit: 'box', done: null }, field: 'product_id', context }])
  assert.deepEqual([form.lines.line_ids[0].values.unit, form.lines.line_ids[0].values.done], ['kg', 2])
  assert.equal(form.touched, 3)
  assert.equal(state.question.text, 'Heavy')
})

test('a line that was saved before is answered as well, its id not sent as a field, and whatever comes of it saving goes on', async () => {
  const saved = [{ id: 5, order_id: { id: 7 }, product_id: { id: 2, name: 'Two' }, unit: 'kg', done: 1, tag_ids: [] }]
  const { form, row, did } = await lines({ saved, onchange: () => ({ value: { unit: 'box', id: 9 } }) })
  await row(0).commit('product_id')
  assert.equal(did('onchange')[0].id, 5)
  assert.equal(Object.hasOwn(did('onchange')[0].values, 'id'), false)
  assert.deepEqual([form.lines.line_ids[0].values.unit, form.lines.line_ids[0].values.id], ['box', 5])
  assert.equal(form.waits.size, 0)
})

test('of a record that is not saved yet a line says nothing of it, and one taken out meanwhile takes nothing in', async () => {
  const { form, screen, row, did } = await lines({ id: 0, onchange: (body) => (body.field ? { value: { unit: 'kg' }, warning: { title: 'Careful', message: 'Heavy', type: 'dialog' } } : {}) })
  await screen.add()
  await nextTick()
  const [line] = form.lines.line_ids
  const answered = row(0).commit('product_id')
  line.removed = true
  await answered
  assert.deepEqual(did('onchange'), [{ values: {}, context: {} }, { values: { order_id: null, product_id: null, unit: null, done: null }, field: 'product_id', context: {} }])
  assert.deepEqual([line.values.unit, state.question], [null, null])
})

test('a list whose model hides the way back to the record never names it', async () => {
  const { screen, row, did } = await lines({ fields: FIELDS.filter((field) => field.name !== 'order_id'), list: '<list editable="bottom"><field name="unit"/></list>' })
  await screen.add()
  await nextTick()
  await row(0).commit('unit')
  assert.deepEqual(did('onchange').map(({ values }) => values), [{}, { unit: null }])
})

test('column_invisible and a cell\'s conditions read the record\'s own values as parent, also as they change', async () => {
  const { form, heads, row, said } = await lines({ saved: [{ id: 1, order_id: { id: 7 }, product_id: { id: 2, name: 'Two' }, unit: 'kg', done: 1, tag_ids: [] }] })
  assert.deepEqual(heads(), ['product_id', 'unit'])
  assert.equal(row(0).parent.values.state, 'draft')
  form.values.state = 'ready'
  assert.deepEqual(heads(), ['product_id', 'unit', 'done'])
  const boxes = () => said().includes('kg') // shown as a text only when it cannot be typed in
  await nextTick()
  assert.equal(boxes(), false)
  form.values.state = 'done'
  await nextTick()
  assert.equal(boxes(), true)
})

test('the buttons of the list\'s header are for the saved lines ticked, and go when their condition says so', async () => {
  const list = `<list editable="bottom"><header><button name="pack" type="object" string="Pack" invisible="parent.state == 'done'"/><button name="7" type="action" string="No"/></header><field name="unit"/></list>`
  const saved = [1, 2, 3].map((id) => ({ id, unit: `u${id}` }))
  const { form, screen, pressed, field, said } = await lines({ list, saved })
  await screen.add() // one that is not saved yet has nothing to tick
  assert.deepEqual(screen.buttons.map((node) => node.attrs.name), ['pack'])
  assert.deepEqual([...screen.saved], [1, 2, 3])
  screen.tick(3)
  screen.tick(1)
  screen.tick(2)
  screen.tick(2)
  screen.press(screen.buttons[0])
  assert.deepEqual(pressed, [['pack', field.model, [3, 1]]])
  await nextTick()
  assert.ok(said().startsWith('Pack 2 selected'))
  screen.remove(form.lines.line_ids[0]) // a line on its way out is not among them
  assert.deepEqual([...screen.picked], [3])
  screen.tickAll()
  assert.deepEqual([...screen.picked], [2, 3])
  screen.tickAll()
  assert.deepEqual([...screen.picked], [])
  form.values.state = 'done'
  assert.equal(screen.buttons.length, 0)
})

test('a view\'s create, edit and delete of the lines are followed, and never give more than the person may do', async () => {
  const saved = [{ id: 1, unit: 'kg' }]
  const drawn = async (attrs) => {
    const { screen, said } = await lines({ list: `<list editable="bottom" ${attrs}><field name="unit"/></list>`, saved })
    const shown = [said().includes('Add a line'), screen.canEdit, screen.kept.removable]
    mounted.unmount()
    return shown
  }
  assert.deepEqual(await drawn(''), [true, true, true])
  assert.deepEqual(await drawn('create="0"'), [false, true, true])
  assert.deepEqual(await drawn('delete="0"'), [true, true, false])
  assert.deepEqual(await drawn('edit="0"'), [false, false, true])
  assert.deepEqual(await drawn('create="1"'), [true, true, true])
})

test('a line\'s cell is empty where its column says so of the line and of its record, and a column hidden at first is offered', async () => {
  const list = `<list><field name="unit" invisible="done &gt; 1 or parent.state == 'done'"/><field name="done" optional="hide"/></list>`
  const { form, screen, heads, said } = await lines({ list, saved: [{ id: 1, unit: 'kilos', done: 1 }, { id: 2, unit: 'boxes', done: 2 }] })
  assert.deepEqual([said().includes('kilos'), said().includes('boxes'), heads()], [true, false, ['unit']])
  assert.deepEqual(screen.optional.map((column) => column.name), ['done'])
  screen.toggleColumn('done')
  form.values.state = 'done'
  await nextTick()
  assert.deepEqual([said().includes('kilos'), heads()], [false, ['unit', 'done']])
})

test('the cell that held up saving is marked until something is typed in it, and on a phone its sheet opens', async () => {
  const visits = []
  globalThis.document = { querySelector: (what) => visits.push(what) && null }
  const lacks = (form, key) => {
    form.lacking = { list: 'line_ids', key, column: 'unit', label: 'Unit' }
    return nextTick()
  }
  const saved = [{ id: 1, unit: 'kg' }, { id: 2, unit: '' }]
  const { form, screen } = await lines({ list: '<list editable="bottom"><field name="unit"/></list>', saved })
  assert.deepEqual(form.lineLists.line_ids.columns().map((column) => column.name), ['unit'])
  const marks = () => rowsOf(mounted._instance.subTree).map(({ setupState }) => [setupState.lacking, setupState.typing])
  assert.deepEqual(marks(), [['', false], ['', false]])
  await lacks(form, form.lines.line_ids[1].key)
  await waitUntil(() => visits.length === 1)
  assert.deepEqual(marks(), [['', false], ['unit', false]])
  screen.kept.change(form.lines.line_ids[1], { unit: 'g' })
  assert.deepEqual(marks(), [['', false], ['', false]])
  device.phone = true
  form.lines.line_ids[1].values.unit = ''
  await nextTick()
  await lacks(form, form.lines.line_ids[1].key)
  await waitUntil(() => visits.length === 2)
  assert.deepEqual(marks(), [['', false], ['unit', true]])
  delete globalThis.document
})

test('the lines\' own totals follow what is typed in them, by the view\'s words, and are left out where some lines are', async () => {
  const list = '<list editable="bottom"><field name="unit" width="70"/><field name="done" sum="Total"/><field name="rank" avg="On average"/></list>'
  const fields = [...FIELDS, { name: 'rank', label: 'Rank', type: 'integer' }]
  const saved = [{ id: 1, unit: 'kg', done: 0.1, rank: 1 }, { id: 2, unit: 'g', done: 0.2, rank: 2 }]
  const { form, screen, said } = await lines({ list, fields, saved })
  const told = () => screen.totals.map((one) => [one.name, one.words, one.text])
  assert.deepEqual(told(), [['done', 'Total', '0.30'], ['rank', 'On average', '1.50']])
  assert.match(said(), /Total 0\.30 +On average 1\.50/u)
  assert.deepEqual(screen.columns.map(screen.widthOf), [{ width: '70px', minWidth: '70px', maxWidth: '70px' }, null, null])
  screen.kept.change(form.lines.line_ids[1], { done: 5 })
  assert.equal(told()[0][2], '5.10')
  screen.remove(form.lines.line_ids[0])
  assert.deepEqual(told(), [['done', 'Total', '5.00'], ['rank', 'On average', '2.00']])
  screen.remove(form.lines.line_ids.find((line) => !line.removed))
  assert.deepEqual(told(), []) // no lines, no total
  mounted.unmount()
  device.phone = true
  assert.match((await lines({ list, fields, saved })).said(), /Done Total 0\.30 Rank On average 1\.50/u)
  device.phone = false
  mounted.unmount()
  const many = await lines({ list, fields, saved: Array.from({ length: 201 }, (_one, at) => ({ id: at + 1, done: 1, rank: 1 })) })
  assert.deepEqual(many.screen.totals, [])
})

test('a total of amounts has a sign while all lines have one currency, which is read with them and never saved', async () => {
  const list = '<list editable="bottom"><field name="price" sum="Total"/></list>'
  const fields = [{ name: 'price', label: 'Price', type: 'monetary', currency_field: 'coin' }, { name: 'coin', label: 'Currency', type: 'many2one', model: 'res.currency' }]
  Object.assign(state, { currencies: { 'res.currency': { 1: { sign: '$', after: false, digits: 2 }, 3: { sign: '¥', after: false, digits: 0 } } } })
  const { form, screen, asked } = await lines({ list, fields, saved: [{ id: 1, price: 2, coin: 3 }, { id: 2, price: 3, coin: 3 }] })
  assert.deepEqual(asked.find(([action]) => action === 'read')[1].fields, ['price', 'coin'])
  assert.deepEqual([screen.totals[0].text, form.lines.line_ids[0].beside], ['¥\u00a05', ['coin']])
  screen.kept.change(form.lines.line_ids[1], { coin: 1 })
  assert.equal(screen.totals[0].text, '5.00', 'two currencies are not added up under one sign')
  const { lineCommands } = await import('../src/forms/lines.js')
  assert.deepEqual(lineCommands(form, 'line_ids'), [])
})

test('lines are in the currency chosen in the form above them, before it is saved, whatever the model answers of their own', async () => {
  const list = '<list editable="bottom"><field name="price" sum="Total"/></list>'
  const coin = { name: 'coin', label: 'Currency', type: 'many2one', model: 'res.currency' }
  const price = { name: 'price', label: 'Price', type: 'monetary', currency_field: 'coin' }
  Object.assign(state, { currencies: { 'res.currency': { 1: { sign: '$', after: false, digits: 2 }, 3: { sign: '¥', after: false, digits: 0 } } } })
  const saved = [{ id: 1, price: 2, coin: 3 }]
  const onchange = () => ({ value: { price: 4, coin: 1 } })
  const ofOrder = await lines({ list, fields: [price, { ...coin, readonly: true, related: 'order_id.currency_id' }], saved, onchange, values: { currency_id: 3 } })
  const shown = () => [ofOrder.screen.totals[0].text, ofOrder.row(0).values.coin]
  assert.deepEqual(shown(), ['¥\u00a02', 3])
  ofOrder.form.values.currency_id = 1
  await nextTick()
  assert.deepEqual(shown(), ['$\u00a02.00', 1])
  mounted.unmount()
  const own = await lines({ list, fields: [price, coin], saved, onchange, values: { currency_id: 1 } })
  await own.row(0).commit('price')
  assert.deepEqual({ ...own.form.lines.line_ids[0].values }, { id: 1, price: 4, coin: 3 }, 'one that is not saved with the line is not taken over')
})

test('the grey text of an empty cell is what the line says in another field, else the view\'s words', async () => {
  const list = `<list editable="bottom"><field name="unit" placeholder="Unit" options="{'placeholder_field': 'code'}"/></list>`
  const fields = [...FIELDS, { name: 'code', label: 'Code', type: 'char' }]
  const { asked, row } = await lines({ list, fields, saved: [{ id: 1, unit: '', code: 'KG' }, { id: 2, unit: '', code: '' }] })
  assert.ok(asked.some(([, body]) => body.fields && body.fields.includes('code')), 'it is read with the lines')
  const grey = (at) => {
    const app = createApp({ render: () => h(FieldWidget, { node: parseXml(list).children[0] }) })
    app.provide('form', row(at))
    app.config.globalProperties.t = (text) => text
    const root = {}
    app.mount(root)
    const [{ given }] = root.children
    app.unmount()
    return given.placeholder
  }
  assert.deepEqual([grey(0), grey(1)], ['KG', 'Unit'])
})

const RANKED = [{ name: 'rank', label: 'Rank', type: 'integer' }, { name: 'unit', label: 'Unit', type: 'char' }]
const RANKS = '<list editable="bottom"><field name="rank" widget="handle"/><field name="unit"/></list>'

test('lines are put in another order by their grips, and their numbers follow and are saved with the record', async () => {
  const saved = [{ id: 1, rank: 10, unit: 'a' }, { id: 2, rank: 10, unit: 'b' }, { id: 3, rank: 20, unit: 'c' }]
  const { form, screen, heads } = await lines({ list: RANKS, fields: RANKED, saved, defaults: { rank: 10, unit: 'd' } })
  const now = () => form.lines.line_ids.map((line) => [line.values.unit, line.values.rank])
  assert.deepEqual(heads(), ['unit']) // the number is for the grip, and no column
  const [first] = screen.lines
  screen.moveLine(first, 2)
  screen.moveLine(first, 1) // past the end it stays
  assert.deepEqual([now(), form.touched], [[['b', 10], ['c', 20], ['a', 10]], 0])
  screen.putBack()
  assert.deepEqual(now(), [['a', 10], ['b', 10], ['c', 20]])
  screen.moveLine(screen.lines[2], -2)
  screen.keepOrder()
  assert.deepEqual([now(), form.touched], [[['c', 10], ['a', 11], ['b', 20]], 1])
  screen.keepOrder() // nothing moved since
  assert.equal(form.touched, 1)
  await screen.add()
  assert.deepEqual(now().at(-1), ['d', 20]) // a new line stays the last one
})

test('a line taken away goes along unseen when the others are put in order', async () => {
  const saved = [{ id: 1, rank: 1, unit: 'a' }, { id: 2, rank: 2, unit: 'b' }, { id: 3, rank: 3, unit: 'c' }]
  const { form, screen } = await lines({ list: RANKS, fields: RANKED, saved })
  screen.remove(screen.lines[1])
  screen.moveLine(screen.lines[0], 1)
  screen.keepOrder()
  assert.deepEqual(form.lines.line_ids.map((line) => [line.id, line.values.rank, line.removed]), [[3, 1, false], [1, 3, false], [2, 2, true]])
})

test('there is no grip where lines are only read, nor where some of them are left out', async () => {
  const saved = [{ id: 1, rank: 1, unit: 'a' }]
  const read = await lines({ list: RANKS.replace(' editable="bottom"', ''), fields: RANKED, saved })
  assert.deepEqual([read.screen.grip, read.heads()], [null, ['unit']])
  mounted.unmount()
  const many = await lines({ list: RANKS, fields: RANKED, saved: Array.from({ length: 201 }, (_one, at) => ({ id: at + 1, rank: 1, unit: 'a' })) })
  assert.equal(many.screen.grip, null)
})
