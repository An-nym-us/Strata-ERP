// Unit tests of which part draws a field, by the look its view asks for: in a form typed in and only read, in a line, in a list or
// on a card, and on a field of a type the look is not for. What each part does itself is tested beside it.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { h, nextTick, reactive } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
globalThis.window = { addEventListener() {}, removeEventListener() {} }
const { state } = await import('../src/shared/store.js')
const { fieldNames, readNames } = await import('../src/views/views.js')
const { parseXml } = await import('../src/views/xml.js')
const { mostOf } = await import('../src/fields/looks.js')
const { setFormats } = await import('../src/server/moments.js')
const FieldWidget = await partOf('../src/fields/FieldWidget.vue')
const FieldValue = await partOf('../src/fields/FieldValue.vue')
setFormats({ tz: 'America/Chicago' })
beforeEach(() => Object.assign(state, { currencies: { 'res.currency': { 1: { sign: '$', after: false, digits: 2 }, 2: { sign: '€', after: true, digits: 2 } } } }))

const nodesIn = (node) => [node, ...(node.children || []).flatMap(nodesIn)]

// A component drawn, its parts as elements with what they are given: { root, first, find(tag), text, close() }.
function drawn(part, props, provided = {}) {
  const app = createApp({ render: () => h(part, props) })
  Object.entries(provided).forEach(([name, value]) => app.provide(name, value))
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const elements = () => nodesIn(root).filter((node) => node.tag)
  return {
    first: () => elements()[0],
    tags: () => elements().map((node) => node.tag),
    find: (tag) => elements().find((node) => node.tag === tag),
    text: () => textOf(root).replace(/[^\S\u00a0]+/gu, ' ').trim(),
    close() {
      assert.deepEqual(problems(), [])
      app.unmount()
    },
  }
}

const nodeOf = (attrs) => ({ tag: 'field', attrs: { name: 'x', ...attrs }, children: [] })
const fieldOf = (type, more) => ({ name: 'x', label: 'The field', type, ...more })
// The field `x` in a form: typed in unless `locked`.
function inForm(type, attrs, { value = null, field = {}, others = {}, values = {}, ...more } = {}) {
  const said = []
  const form = reactive({ fields: { x: fieldOf(type, field), ...others }, values: { x: value, ...values }, model: 'm', id: 1, locked: false, setValue: (name, next) => said.push([name, next]), commit: (name) => said.push(name), ...more })
  return { ...drawn(FieldWidget, { node: nodeOf(attrs) }, { form }), form, said }
}
const inList = (type, attrs, { value = null, field = {}, record = {}, ...more } = {}) => drawn(FieldValue, { field: fieldOf(type, field), attrs: { name: 'x', ...attrs }, value, record: { x: value, ...record }, ...more })
// Which element comes first, with what of it matters.
function firstOf(shown, ...names) {
  const { tag, given } = shown.first()
  shown.close()
  return [tag, ...names.map((name) => given[name])]
}

test('an address is a box with a link beside it where it is typed in, and a link where it is read', () => {
  for (const look of ['url', 'email', 'phone']) {
    const box = inForm('char', { widget: look, placeholder: 'grey' }, { value: 'a.example', field: { size: 40 } })
    const { given } = box.first()
    assert.deepEqual([box.first().tag, given.kind, given['model-value'], given.label, given.placeholder, given.size], ['LinkField', look, 'a.example', 'The field', 'grey', 40])
    given['onUpdate:modelValue']('b.example')
    given.onDone()
    assert.deepEqual(box.said, [['x', 'b.example'], 'x'])
    box.close()
    const read = inForm('char', { widget: look }, { value: 'a.example', locked: true })
    assert.deepEqual([read.first().given.class, read.find('FieldValue').given.attrs.widget, read.find('FieldValue').given.value], ['f-read', look, 'a.example'])
    read.close()
    assert.deepEqual(firstOf(inList('char', { widget: look }, { value: 'a.example' }), 'kind', 'value'), ['ValueLink', look, 'a.example'])
    assert.deepEqual(firstOf(inForm('integer', { widget: look }, { value: 5 }), 'class'), ['span', 'number-box'], 'on a number it is no look')
  }
})

test('a text to copy has its usual box, or its text, and the button beside it', () => {
  const line = inForm('char', { widget: 'CopyClipboardChar' }, { value: 'key' })
  assert.deepEqual([line.first().given.class, line.find('input').given.value, line.find('CopyButton').given.text, line.find('CopyButton').given.what], ['with-copy', 'key', 'key', 'The field'])
  line.close()
  const several = inForm('text', { widget: 'CopyClipboardText' }, { value: 'a\nb' })
  assert.deepEqual([several.find('textarea').given.value, several.find('CopyButton').given.text], ['a\nb', 'a\nb'])
  several.close()
  const read = inForm('text', { widget: 'CopyClipboardText' }, { value: 'a\nb', locked: true })
  assert.deepEqual([read.first().given.class, read.find('FieldValue').given.value], ['f-read lines', 'a\nb'])
  read.close()
  const cell = inList('char', { widget: 'CopyClipboardChar', string: 'Key' }, { value: 'key' })
  assert.deepEqual([cell.text(), cell.find('CopyButton').given.what], ['key', 'Key'])
  cell.close()
})

test('yes or no is a switch everywhere, and stands still for who may not change it', () => {
  const form = inForm('boolean', { widget: 'boolean_toggle' }, { value: true })
  assert.deepEqual([form.first().tag, form.first().given.may, form.first().given.value], ['FieldValue', true, true])
  form.first().given.onEdit(false)
  assert.deepEqual(form.said, [['x', false], 'x'])
  form.close()
  const said = []
  const cell = inList('boolean', { widget: 'boolean_toggle' }, { value: null, may: true, onEdit: (next) => said.push(next) })
  assert.deepEqual([cell.first().tag, cell.first().given['model-value'], cell.first().given.disabled, cell.first().given.label], ['SwitchButton', false, false, 'The field'])
  cell.first().given['onUpdate:modelValue'](true)
  assert.deepEqual(said, [true])
  cell.close()
  assert.deepEqual(firstOf(inList('boolean', { widget: 'boolean_toggle' }, { value: true }), 'disabled'), ['SwitchButton', true])
  assert.deepEqual(firstOf(inList('boolean', { widget: 'boolean_toggle', readonly: '1' }, { value: true, may: true }), 'disabled'), ['SwitchButton', true])
  assert.deepEqual(firstOf(inForm('boolean', {}, { value: true }), 'type'), ['input', 'checkbox'], 'without the look it is the tick it was')
})

test('a share is typed in and read in percent, a number of another look as before', () => {
  assert.deepEqual(firstOf(inForm('float', { widget: 'percentage' }, { value: 0.5, field: { digits: 4 } }), 'model-value', 'digits', 'whole'), ['PercentBox', 0.5, 4, false])
  assert.deepEqual(firstOf(inForm('integer', { widget: 'percentage' }, { value: 1 }), 'whole'), ['PercentBox', true])
  const read = inForm('float', { widget: 'percentage' }, { value: 0.125, locked: true })
  assert.deepEqual([read.first().tag, read.text()], ['span', '12.5\u00a0%'], 'and does not count up')
  read.close()
  const cell = inList('float', { widget: 'percentage' }, { value: 0.5 })
  assert.equal(cell.text(), '50\u00a0%')
  cell.close()
})

test('a bar is full at the number its view says or at the one a field holds, and is none where that is not known', () => {
  const most = (options, record) => mostOf(options ? { options } : {}, record)
  assert.deepEqual([most('', {}), most("{'max_value': 200}", {}), most("{'max_value': 'goal'}", { goal: 80 })], [undefined, 200, 80])
  assert.deepEqual([most("{'max_value': 'goal'}", {}), most("{'max_value': 'goal'}", { goal: 0 }), most("{'max_value': 'goal'}", undefined)], [null, null, null])
  assert.deepEqual(firstOf(inList('integer', { widget: 'progressbar', options: "{'max_value': 'goal'}" }, { value: 40, record: { goal: 80 } }), 'value', 'most', 'editable'), ['ProgressBar', 40, 80, false])
  const hidden = inList('integer', { widget: 'progressbar', options: "{'max_value': 'goal'}" }, { value: 40 })
  assert.deepEqual([hidden.tags(), hidden.text()], [[], '40'], 'the number stands alone, and is no share of a hundred')
  hidden.close()
  const editable = { widget: 'progressbar', options: "{'editable': True}" }
  assert.deepEqual(firstOf(inList('integer', editable, { value: 40, may: true }), 'editable'), ['ProgressBar', true])
  assert.deepEqual(firstOf(inList('integer', editable, { value: 40 }), 'editable'), ['ProgressBar', false])
  const form = inForm('integer', editable, { value: 40, values: { goal: 80 } })
  assert.deepEqual([form.first().tag, form.first().given.record.goal], ['FieldValue', 80])
  form.close()
})

test('choices in sight are drawn by the look, and by the usual box in a line and where they are read', () => {
  const selection = [{ value: 'a', label: 'A' }, { value: 'b', label: 'B' }]
  const link = { model: 'other', domain: "[('kind', '=', kind)]" }
  assert.deepEqual(firstOf(inForm('selection', { widget: 'radio' }, { value: 'a', field: { selection } }), 'choices', 'model-value', 'horizontal'), ['RadioChoice', selection, 'a', false])
  for (const [written, isBeside] of [['true', true], ['True', true], ['false', false], ['False', false]]) {
    assert.deepEqual(firstOf(inForm('selection', { widget: 'radio', options: `{'horizontal': ${written}}` }, { field: { selection } }), 'horizontal'), ['RadioChoice', isBeside])
  }
  assert.deepEqual(firstOf(inForm('selection', { widget: 'selection_badge', required: '1' }, { value: 'b', field: { selection } }), 'choices', 'model-value', 'required'), ['ChoiceButtons', selection, 'b', true])
  for (const look of ['radio', 'selection_badge']) {
    const one = inForm('many2one', { widget: look }, { field: link, values: { kind: 'x' } })
    assert.deepEqual([one.first().tag, one.first().given.look, one.first().given.within()], ['LinkChoice', look, [['kind', '=', 'x']]])
    assert.equal(one.first().children.find((node) => node.tag)?.tag, 'Many2oneField', 'the usual box is there for too many')
    one.close()
    assert.equal(firstOf(inForm('many2one', { widget: look }, { field: link, inLine: true }))[0], 'Many2oneField')
    assert.equal(firstOf(inForm('many2one', { widget: look }, { field: link, locked: true }))[0], 'Many2oneField')
    assert.equal(firstOf(inForm('selection', { widget: look }, { field: { selection }, inLine: true }))[0], 'select')
  }
  const several = inForm('many2many', { widget: 'many2many_checkboxes' }, { value: [4], field: { model: 'other' } })
  assert.deepEqual([several.first().tag, several.first().given['model-value'], several.find('Many2manyTags') !== undefined], ['Many2manyCheckboxes', [4], true])
  several.close()
  assert.equal(firstOf(inForm('many2many', { widget: 'many2many_checkboxes' }, { value: [4], field: { model: 'other' }, locked: true }))[0], 'Many2manyTags')
  assert.deepEqual(firstOf(inList('many2many', { widget: 'many2many_checkboxes' }, { value: [4], field: { model: 'other' } }), 'class'), ['span', 'fv-tags'])
})

test('a link to a record wears its tone in a form that is only read, as in a list', () => {
  const badge = { widget: 'badge', 'decoration-danger': "kind == 'late'" }
  const read = inForm('many2one', badge, { value: { id: 3, name: 'Ada' }, field: { model: 'other' }, values: { kind: 'late' }, locked: true })
  assert.deepEqual([read.first().given.class, read.find('FieldValue').given.record.kind], ['f-read', 'late'])
  read.close()
  const cell = inList('many2one', badge, { value: { id: 3, name: 'Ada' }, field: { model: 'other' }, record: { kind: 'late' } })
  assert.deepEqual([cell.first().given.class, cell.text()], ['pill danger', 'Ada'])
  cell.close()
  for (const [type, tag] of [['many2many', 'Many2manyTags'], ['one2many', 'X2manyList'], ['boolean', 'input']]) {
    assert.equal(firstOf(inForm(type, badge, { value: null, field: { model: 'other' }, locked: true }))[0], tag, 'several records and a tick are no badge')
  }
})

test('a switch in a line may be changed where its condition names the record the line is in', () => {
  const attrs = { widget: 'boolean_toggle', readonly: "parent.state != 'draft'" }
  for (const [parentState, may] of [['draft', true], ['done', false]]) {
    const line = inForm('boolean', attrs, { value: true, inLine: true, parent: { values: { state: parentState } } })
    const { given } = line.first()
    line.close()
    assert.deepEqual([given.may, given.record.parent?.state], [may, parentState])
    assert.deepEqual(firstOf(inList('boolean', attrs, { value: true, may: given.may, record: given.record }), 'disabled'), ['SwitchButton', !may])
  }
})

test('a day is typed in by its options and reads by them, and a stretch of time has both ends', () => {
  const months = { options: "{'min_precision': 'months'}" }
  const box = inForm('date', months, { value: '2026-12-31' })
  assert.deepEqual([box.first().tag, box.first().given.attrs.options, box.first().given['model-value']], ['DateField', months.options, '2026-12-31'])
  box.first().given['onUpdate:modelValue'](null)
  assert.deepEqual(box.said, [['x', null], 'x'])
  box.close()
  const cell = inList('date', months, { value: '2026-12-31' })
  assert.equal(cell.text(), '12/2026')
  cell.close()
  const range = { widget: 'daterange', options: "{'end_date_field': 'stop'}" }
  assert.equal(firstOf(inForm('date', range, { value: '2026-12-01' }))[0], 'DateRange')
  const read = inForm('date', range, { value: '2026-12-01', values: { stop: '2026-12-05' }, locked: true })
  assert.equal(read.find('FieldValue').given.record.stop, '2026-12-05')
  read.close()
  assert.equal(firstOf(inForm('char', range, { value: 'a' }))[0], 'input')
})

test('a stretch of time reads as both ends with an arrow, or as the one there is', () => {
  const read = (value, record, options = "'end_date_field': 'stop'") => {
    const cell = inList('date', { widget: 'daterange', options: `{${options}}` }, { value, record })
    const text = cell.text()
    cell.close()
    return text
  }
  assert.equal(read('2026-12-01', { stop: '2026-12-05' }), '12/01/2026 → 12/05/2026')
  assert.equal(read('2026-12-05', { start: '2026-12-01' }, "'start_date_field': 'start'"), '12/01/2026 → 12/05/2026')
  assert.equal(read('2026-12-01', { stop: null }), '12/01/2026')
  assert.equal(read(null, { stop: '2026-12-05' }), '12/05/2026')
  assert.equal(read(null, { stop: null }), '')
  assert.equal(read('2026-12-01', { stop: null }, "'end_date_field': 'stop', 'always_range': True"), '12/01/2026 →')
  assert.equal(read(null, { stop: null }, "'end_date_field': 'stop', 'always_range': True"), '')
  assert.equal(read('2026-12-01', {}, "'end_date_field': 'stop', 'always_range': True"), '12/01/2026', 'the other end is kept from the person')
  assert.equal(read('2026-12-01', { stop: '2027-01-01' }, "'end_date_field': 'stop', 'min_precision': 'months'"), '12/2026 → 01/2027')
})

test('the fields a look names in its options are read along with the field', () => {
  const fields = { x: fieldOf('date'), stop: fieldOf('date'), goal: fieldOf('integer') }
  const arch = parseXml('<list><field name="x" widget="daterange" options="{\'end_date_field\': \'stop\'}"/><field name="y" options="{\'max_value\': \'goal\'}"/><field name="z" options="{\'max_value\': 5}"/></list>')
  assert.deepEqual(fieldNames(arch, fields), ['x', 'y', 'z', 'stop', 'goal'])
  assert.deepEqual(readNames(arch, [{ name: 'x' }], fields), ['x', 'stop', 'goal'])
})

test('an amount has its sign where it is read, beside its box, in a list and on a number that counts up', async () => {
  const money = { field: { currency_field: 'coin' }, others: { coin: { name: 'coin', type: 'many2one', model: 'res.currency' } } }
  const box = inForm('monetary', {}, { value: 5, values: { coin: 1 }, ...money })
  assert.deepEqual([box.first().given.class, box.find('input').given.value, box.text(), box.first().children.at(-1).given.class], ['number-box money', 5, '$', 'money-sign before'])
  box.form.values.coin = { id: 2, name: 'EUR' }
  await nextTick()
  assert.deepEqual([box.text(), box.first().children.at(-1).given.class], ['€', 'money-sign'])
  box.form.values.coin = null
  await nextTick()
  assert.deepEqual([box.first().given.class, box.text()], ['number-box', ''])
  box.close()
  const read = inForm('monetary', {}, { value: 5, values: { coin: 2 }, locked: true, ...money })
  assert.deepEqual([read.first().tag, read.first().given.show(1234.5), read.first().given.digits], ['CountUp', '1,234.50\u00a0€', 2])
  read.close()
  const cell = inList('monetary', {}, { value: 5, field: money.field, record: { coin: 1 } })
  assert.equal(cell.text(), '$\u00a05.00')
  cell.close()
  const grey = inForm('char', { options: "{'placeholder_field': 'price'}" }, { others: { price: { name: 'price', type: 'monetary', currency_field: 'coin' } }, values: { price: 7, coin: 1 } })
  assert.equal(grey.find('input').given.placeholder, '$\u00a07.00')
  grey.close()
})
