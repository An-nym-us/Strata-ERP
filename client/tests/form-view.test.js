// Tests of the form screen's own wiring that behaviour cannot see: the sources of its parts say
// what the brief asks of them.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { sourceOf } from './component.js'

const sourceIn = (file) => sourceOf(new URL(file, import.meta.url))

test('a form button does not keep the unreachable check for a record that was just made', () => {
  const source = sourceIn('../src/forms/FormView.vue')
  const press = source.slice(source.indexOf('async function press(node)'), source.indexOf('async function pressLines('))
  assert.ok(press.includes('async function press(node)') && press.includes('await followAction('), 'the press handler is found whole')
  assert.doesNotMatch(press, /if \(!form\.id\)/u, 'the check after save() can never take the branch')
  assert.match(press, /if \(waitsForSave\(\) \|\| \(\(dirty\.value \|\| !form\.id\) && !\(await save\(\)\)\)\)/u, 'saving a new record before its button still happens')
})

test('forms and inline lists hand their view to the missing-fields check before saving', () => {
  const form = sourceIn('../src/forms/FormView.vue')
  assert.match(form, /missingFields\(form\.values, fields, names, arch\)/u)
  const list = sourceIn('../src/lists/ListView.vue')
  assert.match(list, /useRowEditing\(\{[\s\S]*?arch: screens\.list/u)
  const rows = sourceIn('../src/lists/rowediting.js')
  assert.match(rows, /rowEditing\(\{[^}]*\barch\b/u)
  assert.match(rows, /missingFields\(now\.values, fields, names, arch\)/u)
})
