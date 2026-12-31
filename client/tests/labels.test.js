// Unit tests of what a form's labels show: a <label for="field"> takes the field's words, its
// required mark and its help, as the field's own label does; a label without for says its string.
import assert from 'node:assert/strict'
import { test } from 'node:test'

const { labelFieldOf, labelOf } = await import('../src/forms/labels.js')
const { parseXml } = await import('../src/views/xml.js')

const fields = {
  name: { name: 'name', label: 'Name', required: true, help: 'What it is called' },
  code: { name: 'code', label: 'Code', required: true, readonly: true },
  note: { name: 'note', label: 'Note' },
}

test('the help the view gives a field stands on its label in place of the field\'s own', () => {
  const arch = parseXml('<form><label for="name"/><field name="name" help="As on the sign"/><label for="note"/><field name="note" help="For the driver"/><label for="code"/><field name="code"/></form>')
  assert.deepEqual(['name', 'note', 'code'].map((name) => labelOf({ tag: 'label', attrs: { for: name } }, fields, arch).help), ['As on the sign', 'For the driver', null])
})

test('a label for a field shows its words, required mark and help; one without for shows only its string', () => {
  const label = (attrs) => labelOf({ tag: 'label', attrs }, fields)
  assert.deepEqual(label({ for: 'name' }), { text: 'Name', required: true, help: 'What it is called' })
  assert.deepEqual(label({ for: 'code' }), { text: 'Code', required: false, help: null }) // a readonly field is not required
  assert.deepEqual(label({ for: 'note' }), { text: 'Note', required: false, help: null })
  assert.deepEqual(label({ for: 'name', string: 'Called' }), { text: 'Called', required: true, help: 'What it is called' })
  assert.deepEqual(label({ string: 'Heading' }), { text: 'Heading', required: false, help: null })
  assert.deepEqual(label({ for: 'gone' }), { text: '', required: false, help: null })
  assert.deepEqual(label({ for: 'constructor' }), { text: '', required: false, help: null }) // only the form's fields are looked at
})

test('a label for a field finds that field and the attributes of its own field element in the view', () => {
  const arch = parseXml(
    '<form><field name="name" required="state == \'draft\'" invisible="archived"/><field name="line_ids"><list><field name="note" required="1"/></list></field><field name="note"/></form>',
  )
  const target = (attrs) => labelFieldOf({ tag: 'label', attrs }, fields, arch)
  assert.equal(target({ for: 'name' }).field, fields.name)
  assert.deepEqual(target({ for: 'name' }).attrs, { name: 'name', required: "state == 'draft'", invisible: 'archived' })
  assert.deepEqual(target({ for: 'note' }).attrs, { name: 'note' }) // the top-level field, not a line's field
  assert.deepEqual(target({ for: 'gone' }), { field: null, attrs: {} })
  assert.deepEqual(target({ for: 'constructor' }), { field: null, attrs: {} })
  assert.deepEqual(labelFieldOf({ tag: 'label', attrs: {} }, fields, arch), { field: null, attrs: {} })
  assert.deepEqual(labelFieldOf({ tag: 'div', attrs: { for: 'name' } }, fields, arch), { field: null, attrs: {} })
  assert.deepEqual(labelFieldOf({ tag: 'label', attrs: { for: 'code' } }, fields, arch), { field: fields.code, attrs: {} }) // not in the view
  assert.deepEqual(labelFieldOf({ tag: 'label', attrs: { for: 'name' } }, fields), { field: fields.name, attrs: {} }) // no view yet
})
