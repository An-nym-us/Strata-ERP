// Unit tests of what the lines inside a form still want filled in when it is saved (lines.js): which line is looked at, by which
// conditions, what the person is told, and the cell they are brought to.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { mountForm } from './form-screen.js'

const { goToEmptyCell, lineCommands, missingInLines, showPageOf } = await import('../src/forms/lines.js')
const { missingFields } = await import('../src/forms/editing.js')
const { listColumns } = await import('../src/views/views.js')
const { findAll, parseXml } = await import('../src/views/xml.js')

const FIELDS = {
  state: { name: 'state', label: 'State', type: 'char' },
  tag_ids: { name: 'tag_ids', label: 'Tags', type: 'many2many', model: 'tag', required: true },
  line_ids: { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'line', required: true },
}
const LINE_FIELDS = {
  unit: { name: 'unit', label: 'Unit', type: 'char' },
  code: { name: 'code', label: 'Code', type: 'char', readonly: true },
  done: { name: 'done', label: 'Done', type: 'float' },
  kept: { name: 'kept', label: 'Kept', type: 'boolean' },
  file: { name: 'file', label: 'File', type: 'binary' },
  facts: { name: 'facts', label: 'Facts', type: 'json' },
}
const COLUMNS = '<field name="unit" required="1" string="Measure"/><field name="done"/>'

// What a list of lines tells its form of itself.
const listOf = (list, form, canAdd = true) => ({ columns: () => listColumns(list, LINE_FIELDS, { parent: form.values }), canAdd: () => canAdd })
// A form with these lines of the field line_ids; `attrs`: what the view says of that field, `columns`: what its list shows.
function formWith(lines, { columns = COLUMNS, attrs = '', values = {} } = {}) {
  const arch = parseXml(`<form><notebook><page string="One"><field name="state"/></page><page string="Two"><field name="line_ids" ${attrs}><list>${columns}</list></field></page></notebook></form>`)
  const form = { arch, fields: FIELDS, values: { state: 'draft', tag_ids: [], line_ids: lines.filter((line) => line.id).map((line) => line.id), ...values }, tabs: {}, lineFields: { line_ids: LINE_FIELDS }, lines: { line_ids: lines } }
  const [list] = findAll(arch, 'list')
  return { ...form, lineLists: { line_ids: listOf(list, form) } }
}
let keys = 0
const line = (id, values, original = values) => ({ key: (keys += 1), id, values, original, removed: false })
const missing = (...args) => missingInLines(formWith(...args), Object.keys(FIELDS))
const cellOf = (...args) => missing(...args).cell?.column || null

afterEach(() => {
  delete globalThis.document
})

test('a new line and a changed one want the cells their list marks required, and are told of by the column\'s own name', () => {
  const made = line(0, { unit: null, done: 1 }, {})
  assert.deepEqual(missing([made]), { lists: [], cell: { list: 'line_ids', key: made.key, column: 'unit', label: 'Measure' } })
  assert.equal(cellOf([line(0, { unit: 'kg', done: null }, {})]), null)
  assert.equal(cellOf([line(5, { unit: '', done: 1 }, { unit: 'kg', done: 1 })]), 'unit')
  assert.equal(cellOf([line(5, { unit: '', done: 2 }, { unit: '', done: 1 })]), 'unit') // something else of it was changed
})

test('a line nobody touched holds up nothing, nor does one that was taken off', () => {
  assert.equal(cellOf([line(5, { unit: null, done: 1 })]), null)
  assert.equal(cellOf([{ ...line(5, { unit: '', done: 2 }, { unit: 'kg', done: 1 }), removed: true }]), null)
  const second = line(0, { unit: '', done: 1 }, {})
  assert.equal(missing([line(5, { unit: null, done: 1 }), second]).cell.key, second.key)
})

test('a line\'s conditions name its own values and, as parent, those of the form', () => {
  const ofForm = { columns: '<field name="unit" required="parent.state == \'draft\'"/>' }
  assert.equal(cellOf([line(0, { unit: '' }, {})], ofForm), 'unit')
  assert.equal(cellOf([line(0, { unit: '' }, {})], { ...ofForm, values: { state: 'done' } }), null)
  const ofLine = { columns: '<field name="unit" required="done &gt; 1"/><field name="done"/>' }
  assert.equal(cellOf([line(0, { unit: '', done: 1 }, {})], ofLine), null)
  assert.equal(cellOf([line(0, { unit: '', done: 2 }, {})], ofLine), 'unit')
})

test('only a cell that shows and can be typed in is asked for, and a yes or no never is', () => {
  for (const attrs of ['column_invisible="parent.state == \'draft\'"', 'invisible="done == 1"', 'readonly="done == 1"']) {
    const columns = `<field name="unit" required="1" ${attrs}/>`
    assert.equal(cellOf([line(0, { unit: '', done: 1 }, {})], { columns }), null, attrs)
    assert.equal(cellOf([line(0, { unit: '', done: 2 }, {})], { columns, values: { state: 'done' } }), 'unit', attrs)
  }
  assert.equal(cellOf([line(0, { code: null, kept: null }, {})], { columns: '<field name="code" required="1"/><field name="kept" required="1"/>' }), null)
  assert.equal(cellOf([line(0, { done: 0 }, {})], { columns: '<field name="done" required="1"/>' }), null) // zero is a value
  assert.equal(cellOf([line(0, { unit: '' }, {})], { attrs: 'readonly="1"' }), null)
  assert.equal(cellOf([line(0, { unit: '' }, {})], { attrs: 'invisible="state == \'draft\'"' }), null)
})

test('a cell nothing can be typed in, or whose value was never read, holds up nothing', () => {
  const columns = '<field name="file" required="1"/><field name="facts" required="1"/>'
  assert.equal(cellOf([line(5, { done: 2, facts: null }, { done: 1, facts: null })], { columns }), null)
})

test('a list no line can be added to is not asked for one', () => {
  const form = formWith([], { attrs: 'required="1"' })
  form.lineLists.line_ids = listOf(findAll(form.arch, 'list')[0], form, false)
  assert.deepEqual(missingInLines(form, Object.keys(FIELDS)).lists, [])
})

test('of the pages a list stands on one that is there is shown, and the page shown stays where it has the list', () => {
  const field = '<field name="line_ids"/>'
  const arch = parseXml(`<form><notebook><page string="First"/><page string="Drafts" invisible="state != 'draft'">${field}</page><page string="Done" invisible="state == 'draft'">${field}</page><page string="All">${field}</page></notebook></form>`)
  const shownFrom = (state, tab) => {
    const form = { arch, values: { state }, tabs: { 'First|Drafts|Done|All': tab } }
    showPageOf(form, 'line_ids')
    return form.tabs['First|Drafts|Done|All']
  }
  assert.deepEqual([shownFrom('draft', 'First'), shownFrom('done', 'First'), shownFrom('done', undefined)], ['Drafts', 'Done', 'Done'])
  assert.deepEqual([shownFrom('draft', 'All'), shownFrom('done', 'Done')], ['All', 'Done'])
})

test('a list of records the view marks required needs one that stays, and the model alone asks for none', () => {
  const required = { attrs: 'required="state == \'draft\'"' }
  assert.deepEqual(missing([]).lists, [])
  assert.deepEqual(missing([], required).lists, ['line_ids'])
  assert.deepEqual(missing([], { ...required, values: { state: 'done' } }).lists, [])
  assert.deepEqual(missing([line(5, { unit: 'kg' })], required).lists, [])
  assert.deepEqual(missing([{ ...line(5, { unit: 'kg' }), removed: true }], required).lists, ['line_ids'])
  assert.deepEqual(missing([{ ...line(5, { unit: 'kg' }), removed: true }, line(0, { unit: 'g' }, {})], required).lists, [])
  const unread = formWith([], required) // its page was never opened: the lines are there and not read
  unread.values.line_ids = [5]
  assert.deepEqual(missingInLines({ ...unread, lines: {}, lineLists: {} }, Object.keys(FIELDS)), { lists: [], cell: null })
  const tags = (attrs) => missingFields({ tag_ids: [] }, FIELDS, ['tag_ids', 'line_ids'], parseXml(`<form><field name="tag_ids" ${attrs}/><field name="line_ids" required="1"/></form>`))
  assert.deepEqual([tags(''), tags('required="1"')], [[], ['tag_ids']])
})

test('what is told to the server of the lines: the new ones, what changed, what was taken off, and nothing of the rest', () => {
  const removed = { ...line(6, { unit: 'kg' }), removed: true }
  const never = { ...line(0, { unit: 'kg' }, {}), removed: true }
  const form = formWith([line(0, { unit: 'g', code: 'x' }, {}), line(5, { id: 5, unit: 'kg', done: 2 }, { id: 5, unit: 'kg', done: 1 }), line(7, { unit: 'kg' }), removed, never])
  assert.deepEqual(lineCommands(form, 'line_ids'), [[0, 0, { unit: 'g' }], [1, 5, { done: 2 }], [2, 6]])
  assert.deepEqual(lineCommands(form, 'tag_ids'), [])
})

test('the page a list stands on is shown, and the caret goes into the marked cell', () => {
  const form = formWith([])
  showPageOf(form, 'line_ids')
  assert.deepEqual(form.tabs, { 'One|Two': 'Two' })
  const did = []
  const box = { focus: (how) => did.push(['focus', how]) }
  const cell = { scrollIntoView: (how) => did.push(['into view', how]), querySelector: () => box }
  globalThis.document = { querySelector: (asked) => (asked === '.lacking' ? cell : null) }
  goToEmptyCell()
  assert.deepEqual(did, [['into view', { block: 'nearest', inline: 'nearest' }], ['focus', { preventScroll: true }]])
  cell.querySelector = () => null // it holds nothing to type in
  goToEmptyCell()
  globalThis.document = { querySelector: () => null }
  goToEmptyCell()
  assert.equal(did.length, 3)
})

test('a form whose line lacks a cell is not saved, says which, and is saved once it is filled in', async () => {
  const arch = parseXml(`<form><field name="state"/><field name="line_ids"><list editable="bottom">${COLUMNS}</list></field></form>`)
  const asked = []
  const model = async (_model, action, body) => {
    asked.push([action, body])
    return { records: [{ id: 1, state: 'draft', line_ids: [5] }] }
  }
  const { app, state, form } = await mountForm({ model: 'm', screens: { fields: { state: FIELDS.state, line_ids: FIELDS.line_ids }, form: arch, may: { create: true, write: true, unlink: true } }, recordId: 1, trail: { record: 1 }, crumbs: [] }, { model })
  form.lineFields.line_ids = LINE_FIELDS
  form.lineLists.line_ids = listOf(findAll(arch, 'list')[0], form)
  const made = line(0, { unit: '', done: 1 }, {})
  form.lines.line_ids = [line(5, { unit: null, done: 1 }), made]
  assert.equal(await state.save(), false)
  assert.deepEqual([globalThis.__form.notices, form.lacking.key, asked.filter(([action]) => action === 'write')], [['Fill in: Lines: Measure'], made.key, []])
  form.lines.line_ids[1].values.unit = 'kg'
  assert.equal(await state.save(), true)
  assert.equal(form.lacking, null)
  assert.deepEqual(asked.find(([action]) => action === 'write')[1].values, { line_ids: [[0, 0, { unit: 'kg', done: 1 }]] })
  app.unmount()
})
