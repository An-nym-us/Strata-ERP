// Parts of a screen by name (client/src/parts.js, shared/own-parts.js): an app's own screen finds every one of them by its name,
// and an editor of screens puts its own in the place of the three it may.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, reactive, resolveComponent } from 'vue'
import { createApp, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
Object.assign(globalThis, { window: { addEventListener() {}, removeEventListener() {} }, addEventListener() {}, removeEventListener() {} })
const { parts, useParts } = await import('../src/parts.js')
const { handOverParts, partFor } = await import('../src/shared/own-parts.js')
const { parseXml } = await import('../src/views/xml.js')

const dashed = (name) => name.replace(/([a-z0-9])([A-Z])/gu, '$1-$2').toLowerCase()
// Draws `root` as an app does, and gives what is read then; `prepare` is given the application before.
function drawn(root, prepare) {
  const app = createApp(root)
  useParts(app)
  prepare(app)
  const said = watchDrawing(app)
  const place = {}
  app.mount(place)
  const text = textOf(place).replace(/\s+/gu, ' ').trim()
  app.unmount()
  assert.deepEqual(said(), [])
  return text
}
const words = (text) => ({ render: () => h('b', text) })
// The part `own` as an editor hands it over: drawn as it is, with a note in `seen` of what it was given.
function marking(own, seen) {
  const inner = { ...own, name: 'MarkedNode' }
  return {
    props: own.props,
    setup: (props) => () => {
      seen.push(props.node.tag || props.node.text)
      return h(inner, { ...props })
    },
  }
}
// What draws the part `name`, or `own` where none was handed over, with `props`.
const drawing = (name, own, props) => ({
  setup() {
    const part = partFor(name, own)
    return () => h(part, props)
  },
})

test('every part is found by its name in a template of an app, in both ways of writing it', () => {
  const found = {}
  drawn({ render: () => h('p', Object.keys(parts).flatMap((name) => [name, dashed(name)]).map((name) => {
    found[name] = resolveComponent(name)
    return name
  })) }, () => {})
  assert.ok(Object.keys(parts).length > 70)
  for (const [name, part] of Object.entries(parts)) {
    assert.equal(found[name], part, name)
    assert.equal(found[dashed(name)], part, dashed(name))
  }
})

test('what an app registers under a name of its own, or under one of these, is what its own templates get', () => {
  const root = { render: () => [h(resolveComponent('app-icon')), h(resolveComponent('delivery-map'))] }
  assert.equal(drawn(root, (app) => app.component('AppIcon', words('mine')).component('DeliveryMap', words('map'))), 'mine map')
})

const view = '<form><group><field name="name"/></group><p>words</p><chatter/></form>'
const form = () => reactive({ id: 1, model: 'res.partner', fields: {}, values: {}, tabs: {}, arch: parseXml(view) })

test('a form draws the parts that were handed over in the place of its own, at every depth, and its own where none was', () => {
  const seen = []
  const text = drawn(drawing('FormNode', parts.FormNode, { node: parseXml(view) }), (app) => {
    app.provide('form', form())
    handOverParts(app, { FormNode: marking(parts.FormNode, seen), ChatterPanel: words('messages stand here') })
  })
  assert.equal(text, 'words messages stand here')
  assert.deepEqual(seen, ['form', 'group', 'field', 'p', 'words', 'chatter'])
  assert.equal(drawn(drawing('ChatterPanel', words('its own')), () => {}), 'its own')
})

test('a card of a board draws the part that was handed over, inside too', () => {
  const seen = []
  const card = parseXml('<card><div><b>bold</b></div></card>')
  const text = drawn({ render: () => h(parts.KanbanCard, { record: { id: 1 }, parts: { card }, at: 0 }) }, (app) => {
    app.provide('board', { names: {}, fields: {}, may: {} })
    handOverParts(app, { KanbanNode: marking(parts.KanbanNode, seen) })
  })
  assert.equal(text, 'bold')
  assert.deepEqual(seen, ['card', 'div', 'b', 'bold'])
})

test('a card opens by a press or Enter, but where the view says it opens nothing; in a catalogue the press adds all the same', () => {
  const pressed = (canOpen, catalog = null) => {
    const root = {}
    let opens = 0
    const app = createApp({ render: () => h(parts.KanbanCard, { record: { id: 1 }, parts: { card: parseXml('<card><b>bold</b></card>'), canOpen }, at: 0, onOpen: () => (opens += 1) }) })
    app.config.warnHandler = () => {}
    app.provide('board', { names: {}, fields: {}, may: {}, catalog })
    app.mount(root)
    const [{ given }] = root.children
    given.onClick()
    const looks = [opens, given.tabindex, given.class.split(' ').includes('still')]
    app.unmount()
    return looks
  }
  assert.deepEqual(pressed(true), [1, 0, false])
  assert.deepEqual(pressed(false), [0, null, true])
  assert.deepEqual(pressed(false, { cards: {} }), [1, 0, false])
})

test('a name nobody asks for is refused: it would never be drawn', () => {
  assert.throws(() => handOverParts(createApp({}), { FormNode: {}, ListView: {} }), /ListView is no part .*FormNode/u)
})
