// Unit tests of the days that keep a record from being saved: in a form, in its lines and in a row of a list.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { reactive } from 'vue'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
const { troubledDate, troubledIn } = await import('../src/forms/date-troubles.js')
const { missingInLines, troubledLine } = await import('../src/forms/lines.js')
const { rowEditing } = await import('../src/lists/rowediting.js')
const { api } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')
const { listColumns } = await import('../src/views/views.js')
const { parseXml } = await import('../src/views/xml.js')

const date = (name, label, more) => ({ name, label, type: 'date', ...more })
const fields = { start: date('start', 'From'), stop: date('stop', 'Until'), name: { name: 'name', label: 'Name', type: 'char' }, at: { name: 'at', label: 'At', type: 'datetime' } }
const LIMITS = "{'min_date': '2026-01-01', 'max_date': '2026-12-31'}"
const RANGE = "{'end_date_field': 'stop', 'max_date': '2026-12-31'}"
const wordsFor = (attrs, values, original = {}, all = fields) => troubledDate([{ name: 'start', ...attrs }], all, values, original)?.words ?? ''

test('a day outside what its view allows is told by the name of the field', () => {
  assert.equal(wordsFor({ options: LIMITS }, { start: '2025-12-31' }), 'From: This may not be before 01/01/2026.')
  assert.equal(wordsFor({ options: LIMITS }, { start: '2027-01-01' }), 'From: This may not be after 12/31/2026.')
  for (const start of ['2026-01-01', '2026-12-31', null]) {
    assert.equal(wordsFor({ options: LIMITS }, { start }), '')
  }
  assert.equal(wordsFor({}, { start: '1900-01-01' }), '')
})

test('what nobody changed holds up nothing, and what nobody can change neither', () => {
  const old = { start: '2025-12-31' }
  assert.equal(wordsFor({ options: LIMITS }, old, old), '', 'an old record is saved with its old day')
  assert.notEqual(wordsFor({ options: LIMITS }, old, { start: '2026-05-05' }), '')
  assert.equal(wordsFor({ options: LIMITS, readonly: '1' }, old), '')
  assert.equal(wordsFor({ options: LIMITS }, old, {}, { ...fields, start: { ...fields.start, readonly: true } }), '')
  assert.equal(troubledDate([{ name: 'gone', options: LIMITS }, { name: 'name', options: LIMITS }], fields, { name: '1900' }, {}), null)
})

test('of two ends the order is held to whichever was changed, and the limits to each', () => {
  const range = { widget: 'daterange', options: RANGE }
  const before = { start: '2026-05-01', stop: '2026-05-09' }
  assert.equal(wordsFor(range, { ...before, stop: '2026-04-01' }, before), 'From: The end is before the start.')
  assert.equal(wordsFor(range, { ...before, start: '2026-06-01' }, before), 'From: The end is before the start.')
  assert.equal(wordsFor(range, { start: '2026-06-01', stop: '2026-05-09' }, { start: '2026-06-01', stop: '2026-05-09' }), '')
  assert.equal(wordsFor(range, { ...before, stop: before.start }, before), '')
  assert.deepEqual(troubledDate([{ name: 'start', ...range }], fields, { ...before, stop: '2027-01-01' }, before), { name: 'stop', words: 'Until: This may not be after 12/31/2026.' })
  assert.equal(wordsFor(range, { start: '2026-06-01', stop: '2026-05-09' }, before, { start: fields.start }), '', 'the other end is kept from the person')
  assert.equal(wordsFor(range, { start: '2026-06-01', stop: '2026-05-09' }, before, { start: fields.start, stop: { ...fields.stop, type: 'datetime' } }), '')
})

test('only the fields a view shows with these values are looked at', () => {
  const arch = parseXml(`<form><field name="name"/><field name="start" invisible="name == 'x'" options="${LIMITS}"/></form>`)
  assert.equal(troubledIn(arch, fields, { name: 'x', start: '2020-01-01' }, {}), null)
  assert.equal(troubledIn(arch, fields, { name: 'y', start: '2020-01-01' }, {}).name, 'start')
})

// A form with one list of lines whose view holds the day of each to a limit, and wants a name of each.
function formWith(lines, { locked = '0', values = {} } = {}) {
  const arch = parseXml(`<list><field name="name" required="1"/><field name="start" readonly="${locked}" options="${LIMITS}"/></list>`)
  return { arch: parseXml(`<form><field name="rows" invisible="kind == 'service'"/></form>`), values: { rows: [], ...values }, fields: { rows: { name: 'rows', label: 'Rows', type: 'one2many' } }, lines: { rows: lines }, lineFields: { rows: fields }, lineLists: { rows: { columns: () => listColumns(arch, fields), canAdd: () => true } } }
}

test('a line that was changed is held to the days of its list, and one nobody touched or that is taken away is not', () => {
  const line = (values, more = {}) => ({ key: 1, id: 4, original: { name: 'a', start: '2026-02-02' }, removed: false, values: { name: 'a', ...values }, ...more })
  assert.deepEqual(troubledLine(formWith([line({ start: '2025-01-01' })])), { name: 'rows', words: 'Rows: From: This may not be before 01/01/2026.' })
  assert.equal(troubledLine(formWith([line({ start: '2026-03-03' })])), null)
  assert.equal(troubledLine(formWith([line({ start: '2025-01-01' }, { removed: true })])), null)
  assert.equal(troubledLine(formWith([line({ name: 'b', start: '2025-01-01' }, { original: { name: 'a', start: '2025-01-01' } })])), null, 'its old day is let be')
  assert.equal(troubledLine(formWith([line({ start: '2025-01-01' }, { id: 0, original: {} })])).name, 'rows')
  const form = formWith([line({ name: '', start: '2025-01-01' })])
  assert.deepEqual(missingInLines(form, ['rows']).cell, { list: 'rows', key: 1, column: 'name', label: 'Name' }, 'what is empty is still found')
})

test('a line is held to its days where its record lets one type them, and not in a list that is hidden now', () => {
  const lines = [{ key: 1, id: 0, original: {}, removed: false, values: { name: 'a', start: '2025-01-01' } }]
  const found = (more) => troubledLine(formWith(lines, more))?.name ?? null
  assert.deepEqual(['draft', 'done'].map((now) => found({ locked: "parent.state != 'draft'", values: { state: now } })), ['rows', null])
  assert.deepEqual(['goods', 'service'].map((kind) => found({ values: { kind } })), ['rows', null])
})

test('a row of a list with such a day stays open, and nothing is sent', async () => {
  const sent = []
  api.model = async (model, action, body) => {
    sent.push(action)
    return action === 'read' ? { records: [{ id: 1, name: 'a', start: body.start || '2026-03-03' }] } : { value: {} }
  }
  const arch = parseXml(`<list editable="bottom"><field name="name"/><field name="start" options="${LIMITS}"/></list>`)
  const record = reactive({ id: 1, name: 'a', start: '2026-02-02' })
  const rows = rowEditing({ model: 'm', fields, names: ['name', 'start'], arch, defaults: {}, records: () => [record] })
  await rows.edit(record)
  rows.set('start', '2027-01-01')
  assert.equal(await rows.leave(), false)
  assert.deepEqual([rows.row.value?.id, sent, state.message?.text], [1, [], 'From: This may not be after 12/31/2026.'])
  rows.set('start', '2026-03-03')
  assert.equal(await rows.leave(), true)
  assert.ok(sent.includes('write'))
})
