// Unit tests of a text on a form for somebody who may only read it: its lines stand as they were written.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h } from 'vue'
import { createApp, partOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const FieldWidget = await partOf('../src/fields/FieldWidget.vue')

// What is drawn of a field of this type that is only read: { words, looks: its classes that say how it stands }.
function readAs(type, more = {}) {
  const form = { fields: { answers: { name: 'answers', label: 'Answers', type } }, values: { answers: 'Your name\n  Ada' }, model: 'message', id: 1, locked: true, ...more }
  const root = {}
  const app = createApp({ setup: () => () => h(FieldWidget, { node: { tag: 'field', attrs: { name: 'answers' }, children: [] } }) })
  app.provide('form', form)
  const problems = watchDrawing(app)
  app.mount(root)
  assert.deepEqual(problems(), [])
  const [{ text, given }] = root.children
  return { words: text, looks: given.class }
}

test('a text that is only read keeps its lines, and what is one line by its kind or in a table does not', () => {
  assert.deepEqual(readAs('text'), { words: 'Your name\n  Ada', looks: 'f-read lines' })
  assert.equal(readAs('char').looks, 'f-read')
  assert.equal(readAs('text', { inLine: true }).looks, 'f-read')
  const css = readFileSync(new URL('../src/styles/tables-and-forms.css', import.meta.url), 'utf8')
  assert.match(css, /\.f-read\.lines \{\s*white-space: pre-wrap;/u)
})
