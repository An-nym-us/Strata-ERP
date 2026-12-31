// Unit tests of the labels on a board's card: <label for="..."/> before a value, in the words a form has for it.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
globalThis.window = { addEventListener() {}, removeEventListener() {} }
const { parseXml } = await import('../src/views/xml.js')
const KanbanNode = await partOf('../src/boards/KanbanNode.vue')
const FieldValue = await partOf('../src/fields/FieldValue.vue')

const fields = { due: { name: 'due', label: 'Due', type: 'char' }, open: { name: 'open', label: 'Open', type: 'integer' }, paid: { name: 'paid', label: 'Paid', type: 'boolean' }, tags: { name: 'tags', label: 'Tags', type: 'many2many', model: 'tag' } }
const nodesIn = (node) => [node, ...(node.children || []).flatMap(nodesIn)]

// The labels a card with this inside shows for a record, and all its words.
function cardWith(inside, record) {
  const arch = parseXml(`<card>${inside}</card>`)
  const app = createApp({ render: () => h(KanbanNode, { node: arch, record }) })
  app.component('KanbanNode', KanbanNode).component('FieldValue', FieldValue)
  app.config.globalProperties.t = (text) => text
  app.provide('board', { fields, may: { write: true }, names: { context: {}, uid: 1 }, change() {}, press() {} })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const labels = nodesIn(root).filter((node) => node.given?.class === 'k-label').map(textOf)
  const words = textOf(root).replace(/\s+/gu, ' ').trim()
  assert.deepEqual(problems(), [])
  app.unmount()
  return { labels, words }
}

test('a label says the name of the field it is for, or its own words', () => {
  assert.deepEqual(cardWith('<label for="due"/><field name="due"/>', { due: 'soon' }), { labels: ['Due'], words: 'Due soon' })
  assert.deepEqual(cardWith('<label for="due" string="Until"/><field name="due"/>', { due: 'soon' }).labels, ['Until'])
  assert.deepEqual(cardWith('<label string="Of the order"/>', {}).labels, ['Of the order'])
  assert.deepEqual(cardWith('<label>Until <field name="due"/></label>', { due: 'soon' }), { labels: [], words: 'Until soon' }, 'one that says neither shows what is in it')
})

test('a condition on a card asks a field called uid before who is signed in', () => {
  assert.equal(cardWith('<field name="due" invisible="uid == 9"/>', { due: 'soon', uid: 9 }).words, '')
  assert.equal(cardWith('<field name="due" invisible="uid == 1"/>', { due: 'soon', uid: 9 }).words, 'soon')
})

test('a label goes with its value: none, or one that is kept from the person, has no label either', () => {
  for (const due of [null, undefined, '']) {
    assert.deepEqual(cardWith('<label for="due"/><field name="due"/>', { due }), { labels: [], words: '' })
  }
  assert.deepEqual(cardWith('<label for="tags"/>', { tags: [] }).labels, [])
  assert.deepEqual(cardWith('<label for="gone" string="Secret"/>', {}).labels, [])
  assert.deepEqual(cardWith('<label for="open"/><field name="open"/>', { open: 0 }), { labels: ['Open'], words: 'Open 0' }, 'nought is a value')
  assert.deepEqual(cardWith('<label for="paid"/><field name="paid"/>', { paid: false }).labels, ['Paid'])
  assert.deepEqual(cardWith('<label for="due" invisible="open == 0"/>', { due: 'soon', open: 0 }).labels, [])
})
