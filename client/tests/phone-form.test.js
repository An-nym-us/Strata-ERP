// Unit tests of the buttons a form shows in a phone's bar and in the menu beside it: the real form, drawn, with a small server
// behind it. Which buttons there are, when each is hidden or cannot be pressed, what it says and what a press calls.
import assert from 'node:assert/strict'
import { afterEach, beforeEach, test } from 'node:test'
import { h, nextTick } from 'vue'

import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
globalThis.window = { addEventListener() {}, removeEventListener() {}, getComputedStyle: () => unmoving, history: { state: null } }
globalThis.requestAnimationFrame = (then) => setImmediate(then)
globalThis.location = { hash: '' }

const { api } = await import('../src/server/api.js')
const { device } = await import('../src/shared/device.js')
const { handOverParts } = await import('../src/shared/own-parts.js')
const { loadViews } = await import('../src/shared/store.js')
const { headerButtons, wordsOf } = await import('../src/forms/buttons.js')
const { parseXml } = await import('../src/views/xml.js')

const router = `data:text/javascript;base64,${Buffer.from(`
  export const RouterLink = {}
  export const useRoute = () => ({ query: {}, path: '/a/6/12' })
  export const useRouter = () => ({ replace: async () => {}, push: async () => {} })
  export const onBeforeRouteLeave = () => {}
  export const onBeforeRouteUpdate = () => {}
`).toString('base64')}`
const FormView = await partOf('../src/forms/FormView.vue', { 'vue-router': router })
const parts = { FormNode: await partOf('../src/forms/FormNode.vue'), LowBar: { render() {
  return h('bar', this.$slots.default())
} }, GearMenu: { props: ['parts'], render: () => null } }

const FIELDS = [{ name: 'name', label: 'Name', type: 'char' }, { name: 'state', label: 'State', type: 'char' }, { name: 'late', label: 'Late', type: 'boolean' }]

let models = 0
let app = null
beforeEach(() => (device.phone = true))
afterEach(() => app?.unmount())

// Opens record 5, whose values are `kept` (nothing: it is gone), in a form of `arch`. `calls` are the methods asked for; `hold`
// keeps the next of them from answering until it is called.
async function openForm(arch, kept) {
  const it = { calls: [], kept }
  api.model = async (model, action, body) => {
    if (action.startsWith('call/')) {
      it.calls.push(action.slice(5))
      await it.waits
      return { result: null }
    }
    return { get_views: () => ({ fields: FIELDS, may: { create: true, write: true, unlink: true }, views: { form: { id: 3, arch } } }), read: () => ({ records: it.kept ? [{ id: body.ids[0], ...it.kept }] : [] }) }[action]()
  }
  const model = `phone.form${(models += 1)}`
  const screens = await loadViews(model, [[3, 'form']])
  app = createApp({ render: () => h(FormView, { model, screens, recordId: 5, trail: { action: 6, record: 5, links: [], from: null }, action: { id: 6, defaults: {} }, crumbs: [] }) })
  app.config.globalProperties.t = (text) => text
  app.directive('focus', {})
  Object.entries(parts).forEach(([name, part]) => app.component(name, part))
  handOverParts(app, { FormNode: parts.FormNode })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const view = app._instance.subTree.component.setupState
  await waitUntil(() => (view.version || view.missing) && !view.form.busy)
  const found = (node) => (node.tag === 'bar' ? [node] : (node.children || []).flatMap(found))
  const items = () => view.overflow.flatMap((part) => part.items)
  return Object.assign(it, { root, view, items, problems, bar: () => textOf(found(root)[0]).replace(/\s+/gu, ' ').trim(), menu: () => items().map((item) => item.label) })
}
const pick = (it, label) => it.items().find((item) => item.label === label)

test('two buttons that call the same method under opposite conditions take turns in the bar, as on a computer', async () => {
  const it = await openForm('<form><header><button name="check" type="object" string="Check" invisible="late"/><button name="check" type="object" string="Check late ones" invisible="not late"/></header><field name="name"/><field name="late"/></form>', { name: 'One', late: false })
  assert.equal(it.bar(), 'Check')
  it.kept = { name: 'One', late: true }
  await it.view.form.press(it.view.inBar[0])
  await waitUntil(() => it.view.form.values.late === true && !it.view.form.busy)
  assert.equal(it.bar(), 'Check late ones')
  assert.deepEqual([it.calls, it.problems()], [['check'], []])
})

test('a window made narrow and wide again draws each thing of the header as itself', async () => {
  const it = await openForm('<form><header><button name="go" type="object" string="Go"/><button name="back" type="object" string="Back"/><field name="state"/></header><field name="name"/></form>', { name: 'One', state: 'new' })
  const drawn = (node) => (node.tag === 'bar' ? [] : [...(['button', 'FieldWidget'].includes(node.tag) ? [textOf(node).trim() || 'a field'] : []), ...(node.children || []).flatMap(drawn)])
  const header = () => drawn(it.root).filter((words) => ['Go', 'Back', 'a field'].includes(words))
  assert.deepEqual(header(), ['a field', 'a field'], 'on a phone the buttons are in the bar at the bottom')
  device.phone = false
  await nextTick()
  assert.deepEqual(header(), ['Go', 'Back', 'a field', 'a field'])
  device.phone = true
  await nextTick()
  assert.deepEqual(header(), ['a field', 'a field'])
  assert.deepEqual(it.problems(), [])
})

test('a header that is hidden hides its buttons, and one inside a list of lines has none for the record', async () => {
  const arch = '<form><header invisible="state == \'done\'"><button name="go" type="object" string="Go"/></header><header><button name="back" type="object" string="Back"/></header><field name="line_ids"><list><header><button name="split" type="object" string="Split"/></header><field name="name"/></list></field><field name="state"/></form>'
  const it = await openForm(arch, { state: 'new' })
  assert.equal(it.bar(), 'Go Back')
  assert.ok(!it.menu().includes('Split'))
  app.unmount()
  assert.equal((await openForm(arch, { state: 'done' })).bar(), 'Back')
  const inside = parseXml('<form><group invisible="late"><header><button name="a"/><button name="b" invisible="state"/><field name="state"/></header></group></form>')
  assert.deepEqual(headerButtons(inside).map(({ node, asked }) => [node.attrs.name, asked]), [['a', ['late']], ['b', ['late', 'state']]], 'what a header stands in hides it too')
  assert.deepEqual(headerButtons(parseXml('<form/>')), [])
})

test('a button in the menu cannot be pressed where the computer\'s is grey: of a kind nobody knows, and while something is under way', async () => {
  const it = await openForm('<form><header><button name="a" type="object" string="A"/><button name="b" type="object" string="B"/><button name="c" type="object"><span>Finish</span> it</button><button name="d" string="Odd"/></header><field name="name"/></form>', { name: 'One' })
  assert.equal(it.bar(), 'A B')
  assert.deepEqual(it.menu().slice(0, 2), ['Finish it', 'Odd'], 'it says what stands inside it, not its method\'s name')
  assert.deepEqual([pick(it, 'Finish it').disabled, pick(it, 'Odd').disabled, pick(it, 'New').disabled], [false, true, undefined])
  let goOn = null
  it.waits = new Promise((done) => {
    goOn = done
  })
  const pressed = pick(it, 'Finish it').run()
  await waitUntil(() => it.calls.length === 1)
  assert.ok(it.items().length > 2 && it.items().every((item) => item.disabled), 'nothing is called a second time')
  goOn()
  await pressed
  await waitUntil(() => !it.view.form.busy)
  assert.equal(pick(it, 'Finish it').disabled, false)
})

test('New is not offered while there is something to save; Save is then in the bar and every button of the header in the menu', async () => {
  const it = await openForm('<form><header><button name="a" type="object" string="A"/></header><field name="name"/></form>', { name: 'One' })
  assert.ok(it.menu().includes('New'))
  it.view.form.setValue('name', 'Two')
  await nextTick()
  assert.equal(it.bar(), 'Save Discard')
  assert.deepEqual([it.menu().includes('New'), it.menu()[0]], [false, 'A'])
})

test('a record that is gone offers no button of its header', async () => {
  const it = await openForm('<form><header><button name="a" type="object" string="A"/><button name="b" type="object" string="B"/><button name="c" type="object" string="C"/></header><field name="name"/></form>', null)
  assert.equal(it.view.missing, true)
  assert.deepEqual([it.bar(), it.menu()], ['New', []])
})

test('a button says its text, else what stands inside it with its fields, else its method', () => {
  const words = (xml, values = {}) => wordsOf(parseXml(xml), { count: { name: 'count', type: 'integer' } }, values)
  assert.equal(words('<button name="go" string="Go"><i>x</i></button>'), 'Go')
  assert.equal(words('<button name="go"><field name="count"/><b> Orders</b><field name="hidden"/></button>', { count: 3 }), '3 Orders')
  assert.equal(words('<button name="go"/>'), 'go')
  assert.equal(words('<button name="go"><i class="fa"/></button>'), 'go')
})
