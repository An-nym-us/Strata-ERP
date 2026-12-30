// The Studio draws a form and a card with the client's own parts and marks where each element of the view came to stand
// (apps/studio/editor/src/screens/EditableNode.js): it hands its marking parts over, and every element inside has to be marked too,
// or it could not be picked, dragged or outlined.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h, reactive } from 'vue'

import { createApp, textOf, watchDrawing } from '../../client/tests/drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.Node = { ELEMENT_NODE: 1 }
const { EditableCardNode, EditableNode } = await import('../../apps/studio/editor/src/screens/EditableNode.js')
const { default: ChatterPlace } = await import('../../apps/studio/editor/src/screens/ChatterPlace.vue')
const { keyOf, placeOf, withoutMade } = await import('../../apps/studio/editor/src/screens/places.js')
const { useParts } = await import('@client/parts.js')
const { handOverParts } = await import('@client/shared/own-parts.js')
const { parseXml } = await import('@client/views/xml.js')

// Draws `node` as the Studio does; what is read then, and the tags of the elements that were marked.
function drawn(part, node, given) {
  const marks = new Map()
  const app = createApp({ render: () => h(part, { node: parseXml(node), record: { id: 1 } }) })
  useParts(app)
  app.provide('drawn', marks)
  Object.entries(given).forEach(([name, value]) => app.provide(name, value))
  handOverParts(app, { FormNode: EditableNode, KanbanNode: EditableCardNode, ChatterPanel: ChatterPlace })
  const said = watchDrawing(app)
  const place = {}
  app.mount(place)
  const text = textOf(place).replace(/\s+/gu, ' ').trim()
  const tags = [...marks.values()].map((one) => one.node.tag).sort()
  app.unmount()
  assert.deepEqual([said(), marks.size], [[], 0], 'what is gone from the page is marked no longer')
  return { tags, text }
}

test('every element of a form is marked, and its messages are only a place in the Studio', () => {
  const view = '<form><header><button string="Go"/></header><sheet><group><group><separator string="Who"/></group></group><notebook><page string="More"><p>inside</p></page></notebook></sheet><chatter/></form>'
  const form = reactive({ id: 1, model: 'res.partner', fields: {}, values: {}, tabs: {}, arch: parseXml(view) })
  const { tags, text } = drawn(EditableNode, view, { form })
  // A tab itself is drawn by the notebook it is in.
  assert.deepEqual(tags, ['button', 'chatter', 'form', 'group', 'group', 'header', 'notebook', 'p', 'separator', 'sheet'])
  assert.equal(text, 'Go Who More inside Messages and activities of the record stand here.')
})

test('every element of a card is marked', () => {
  const { tags, text } = drawn(EditableCardNode, '<card><div><b>bold</b></div><footer>low</footer></card>', { board: { names: {}, fields: {}, may: {} } })
  assert.deepEqual([tags, text], [['b', 'card', 'div', 'footer'], 'bold low'])
})

test('a smart button the engine made by itself has no place on the screen, one of the view has the one the server finds it by', () => {
  const button = (name, made) => `<button type="linked"${made} name="${name}"/>`
  const arch = withoutMade(parseXml(`<form><div name="button_box">${button('a.b', ' made="1"')}${button('c.d', '')}</div><button name="go" type="object">Go</button></form>`))
  const [box, go] = arch.children
  assert.deepEqual(box.children.map((child) => child.attrs.name), ['c.d'])
  assert.deepEqual([placeOf(arch, box.children[0]), placeOf(arch, go)].map(keyOf), ['button|c.d|1', 'button|go|1'])
  assert.equal(go.children[0].text, 'Go')
})

test('the Studio hands over these three when it starts', () => {
  const main = readFileSync(new URL('../../apps/studio/editor/src/main.js', import.meta.url), 'utf8')
  assert.match(main, /^handOverParts\(app, \{ FormNode: EditableNode, KanbanNode: EditableCardNode, ChatterPanel: ChatterPlace \}\)$/mu)
})
