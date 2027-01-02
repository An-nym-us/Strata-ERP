// Unit tests of a record's smart buttons: the real form, drawn, with a small server behind it. Which there are and where they
// stand, what each says with its count, that one question brings all counts, what has no room, and what a press opens.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { h } from 'vue'

import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { nextTurn, waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
globalThis.window = { addEventListener() {}, removeEventListener() {}, getComputedStyle: () => unmoving, history: { state: null } }
globalThis.requestAnimationFrame = (then) => setImmediate(then)
globalThis.location = { hash: '' }
globalThis.document = { activeElement: null }
const measured = []
const unseeing = { observe() {}, disconnect() {} }
globalThis.ResizeObserver = function ResizeObserver(tell) {
  measured.push(tell)
  return unseeing
}
globalThis.MutationObserver = function MutationObserver() {
  return unseeing
}

const { api } = await import('../src/server/api.js')
const { device } = await import('../src/shared/device.js')
const { loadViews, state } = await import('../src/shared/store.js')
const { linkedAction } = await import('../src/shared/actions.js')
const { insteadIn, leadsTo } = await import('../src/shared/trail.js')
const { saidBy, smartButtons } = await import('../src/forms/smart-buttons.js')
const { parseXml } = await import('../src/views/xml.js')

const router = `data:text/javascript;base64,${Buffer.from(`
  export const useRoute = () => ({ query: {}, path: '/a/6/12' })
  export const useRouter = () => ({ replace: async () => {}, push: async () => {} })
  export const onBeforeRouteLeave = () => {}
  export const onBeforeRouteUpdate = () => {}
  export const RouterLink = {}
`).toString('base64')}`
const FormView = await partOf('../src/forms/FormView.vue', { 'vue-router': router })
const SmartButtons = await partOf('../src/forms/SmartButtons.vue')
const slotted = (tag) => ({ render: ({ $slots }) => h(tag, $slots.default?.()) })
const parts = {
  FormNode: await partOf('../src/forms/FormNode.vue'),
  SmartButtons,
  StatIcon: await partOf('../src/forms/StatIcon.vue'),
  AppIcon: { props: ['name'], setup: (props) => () => h('app', props.name) },
  CountUp: { props: { value: Number, show: Function }, setup: (props) => () => h('span', props.show(props.value)) },
  LowBar: slotted('bar'),
  MenuDrop: { props: { open: Boolean }, render: ({ open, $slots }) => (open ? h('drop', $slots.default()) : null) },
  GearMenu: { render: () => null },
}

const FIELDS = [{ name: 'name', label: 'Name', type: 'char' }, { name: 'state', label: 'State', type: 'char' }, { name: 'trips', label: 'Trips', type: 'integer' }, { name: 'on_hand', label: 'On Hand', type: 'float', digits: 2 }]
const BOX = `<div name="button_box" class="oe_button_box">
  <button type="linked" name="trip.move.trip_id" string="Moves" opens="9" follows="=" link-string="Trip"/>
  <button type="linked" name="trip.scrap.trip_id" string="Scrap" invisible="state == 'draft'" action="12"/>
  <button type="action" name="14" class="oe_stat_button"><field name="trips" widget="statinfo"/></button>
  <button type="object" name="begin" string="New Trip"/></div>`
const FORM = `<form><header><button name="validate" type="object" string="Validate"/></header><sheet>${BOX}<h1><field name="name"/></h1></sheet></form>`

let app = null
let models = 0
afterEach(() => {
  app?.unmount()
  app = null
  device.phone = false
})

const find = (node, wanted) => (wanted(node) ? node : (node.children || []).map((child) => find(child, wanted)).find(Boolean))
const said = (node) => textOf(node).replace(/\s+/gu, ' ').trim()

// Opens a record in a form of `arch`: { root, asked: what the server was asked for the counts, smart: the buttons' component }.
async function openForm({ arch = FORM, values = { name: 'WH/1', state: 'done', trips: 4 }, counts = {}, windows, recordId = 5, inWindow = false, refuse = false } = {}) {
  const it = { asked: [], done: [], root: {} }
  api.model = async (model, action, body) => {
    if (action === 'linked_counts') {
      it.asked.push(body)
      if (refuse) {
        throw new Error('no')
      }
      return { counts, windows }
    }
    return { get_views: () => ({ fields: FIELDS, may: { create: true, write: true, unlink: true }, views: { form: { id: 3, arch } } }), read: () => ({ records: values ? [{ id: body.ids[0], ...values }] : [] }), default_get: () => ({ values }), onchange: () => ({ value: {} }), 'call/begin': () => ({ result: null }) }[action]()
  }
  models += 1
  const model = `smart.form${models}`
  const screens = await loadViews(model, [[3, 'form']])
  app = createApp({ render: () => h(FormView, { model, screens, recordId, inWindow, trail: { action: 6, record: recordId || 'new', links: [], from: null }, action: { id: 6, defaults: {} }, crumbs: [], onDone: (next) => it.done.push(next) }) })
  app.config.globalProperties.t = (text) => text
  Object.entries(parts).forEach(([name, part]) => app.component(name, part))
  const problems = watchDrawing(app)
  app.mount(it.root)
  const form = () => app._instance.subTree.component.setupState
  Object.defineProperty(it, 'form', { get: form })
  it.row = () => find(it.root, (node) => node.tag === 'div' && (node.children || []).some((child) => child.tag === 'div' && (child.children || []).some((one) => one.tag === 'button' && said(one).includes('Moves'))))
  it.words = () => {
    const row = it.row()
    return row ? row.children.find((one) => one.tag === 'div').children.filter((one) => one.tag === 'button').map(said) : []
  }
  await waitUntil(() => (form().version || form().missing) && !form().form.busy)
  await waitUntil(() => !(form().boxed.length && recordId && values) || it.asked.length || !arch.includes('linked'))
  await nextTurn()
  assert.deepEqual(problems(), [])
  return it
}

test('the box\'s buttons are found with what hides them, and not those of a header or of a field\'s own lines', () => {
  const tree = parseXml(`<form><header><button name="a"/></header><sheet invisible="x"><div class="more oe_button_box" invisible="y"><div><button name="b" invisible="z"/></div><field name="f"><form><div name="button_box"><button name="c"/></div></form></field></div><div><button name="d"/></div></sheet></form>`)
  assert.deepEqual(smartButtons(tree).map(({ node, asked }) => [node.attrs.name, asked]), [['b', ['x', 'y', 'z']]])
  assert.deepEqual(smartButtons(parseXml('<form/>')), [])
})

test('what a button says: a count of links, a field\'s number and its label, words of its own, and a count not known yet', () => {
  const fields = Object.fromEntries(FIELDS.map((field) => [field.name, field]))
  const says = (xml, values, counts = {}) => {
    const { count, value, words } = saidBy(parseXml(xml), fields, values, counts)
    return [count, value, words]
  }
  const linked = '<button type="linked" name="a.b.c" string="Orders"/>'
  assert.deepEqual(says(linked, {}), ['', null, 'Orders'])
  assert.deepEqual(says(linked, {}, { 'a.b.c': { count: 0, more: false } }), ['0', 0, 'Orders'])
  assert.deepEqual(says(linked, {}, { 'a.b.c': { count: 1000, more: true } }), ['1,000+', null, 'Orders'])
  assert.deepEqual(says('<button name="1"><field name="trips" widget="statinfo" string="On Hand"/></button>', { trips: 3 }), ['3', 3, 'On Hand'])
  assert.deepEqual(says('<button name="1"><field name="trips" widget="statinfo"/></button>', { trips: null }), ['0', null, 'Trips'])
  assert.deepEqual(says('<button name="1"><div><field name="trips"/> <span>on their way</span></div></button>', { trips: 2 }), ['2', 2, 'on their way'])
  assert.deepEqual(says('<button name="1" string="Go"><field name="gone"/><field name="trips" invisible="trips == 2"/></button>', { trips: 2 }), ['', null, 'Go'])
  assert.deepEqual(says('<button name="open"/>', {}), ['', null, 'open'])
})

test('they stand above the form with their counts, asked for with one question, and no longer in it', async () => {
  const it = await openForm({ counts: { 'trip.move.trip_id': { count: 3, more: false }, 'trip.scrap.trip_id': { count: 0, more: false } } })
  assert.deepEqual(it.words(), ['3 Moves', '4 Trips', 'New Trip'])
  assert.equal(it.asked.length, 1)
  assert.deepEqual([it.asked[0].id, it.asked[0].links], [5, ['trip.move.trip_id', 'trip.scrap.trip_id']])
  assert.equal(said(it.root).split('Moves').length, 2, 'once on the screen')
  const header = find(it.root, (node) => (node.children || []).some((one) => one.tag === 'button' && said(one) === 'Validate'))
  assert.ok(!said(header).includes('Moves'), 'what changes the state stays in its own row')
})

test('a window its view says to count is asked for in the same question and shows its number', async () => {
  const arch = FORM.replace('<button type="object" name="begin"', '<button type="action" name="15" counts="1" string="Late"/><button type="action" name="16" string="All"/>$&')
  const it = await openForm({ arch, counts: { 'trip.move.trip_id': { count: 3, more: false } }, windows: { 15: { count: 10000, more: true } } })
  assert.deepEqual(it.words(), ['3 Moves', 'Scrap', '4 Trips', '10,000+ Late', 'All', 'New Trip'])
  assert.deepEqual([it.asked.length, it.asked[0].links, it.asked[0].windows], [1, ['trip.move.trip_id', 'trip.scrap.trip_id'], [15]])
})

test('one that is hidden now is neither drawn nor counted, and a new or missing record has none at all', async () => {
  const draft = await openForm({ values: { name: 'WH/1', state: 'draft', trips: 0 } })
  assert.deepEqual(draft.words(), ['Moves', 'New Trip'])
  assert.deepEqual(draft.asked[0].links, ['trip.move.trip_id'])
  app.unmount()
  const fresh = await openForm({ recordId: 0, values: { state: 'done' } })
  assert.equal(fresh.row(), undefined)
  assert.equal(fresh.asked.length, 0)
  assert.ok(!said(fresh.root).includes('Moves'))
  app.unmount()
  const gone = await openForm({ values: null })
  assert.ok(!said(gone.root).includes('Moves'))
  assert.equal(gone.asked.length, 0)
})

test('a form without a box asks nothing', async () => {
  const it = await openForm({ arch: '<form><sheet><field name="name"/></sheet></form>' })
  assert.equal(it.asked.length, 0)
  assert.equal(it.form.boxed.length, 0)
})

// The component of the buttons on screen, for what no plain object can be pressed for.
const smartOf = (vnode) => {
  if (vnode?.component?.type.name === 'SmartButtons') {
    return vnode.component.setupState
  }
  const inside = [vnode?.component?.subTree, ...(Array.isArray(vnode?.children) ? vnode.children : [])].filter(Boolean)
  return inside.map(smartOf).find(Boolean)
}

test('beside the name the last ones give way to More, which holds them with their counts', async () => {
  const it = await openForm({ counts: { 'trip.move.trip_id': { count: 3, more: false } } })
  const smart = smartOf(app._instance.subTree)
  assert.equal(smart.inSight, 4)
  // Room for two of them and More: each is 100 wide.
  Object.defineProperties(it.row(), { clientWidth: { value: 300 }, scrollWidth: { get: () => (100 * smart.inSight) + (smart.inSight < 4 ? 100 : 0) } })
  measured.at(-1)()
  await waitUntil(() => smart.inSight === 2)
  assert.deepEqual(it.words(), ['3 Moves', 'Scrap'])
  const more = () => find(it.root, (node) => node.tag === 'button' && said(node).startsWith('More'))
  assert.equal(said(more()), 'More +2')
  more().given.onClick()
  await nextTurn()
  assert.deepEqual(find(it.root, (node) => node.tag === 'drop').children.filter((one) => one.tag === 'button').map(said), ['Trips 4', 'New Trip'])
  await smart.press(smart.entries[3])
  assert.equal(smart.open, false)
})

test('one marked hide_empty is there only once it counts something', async () => {
  const arch = FORM.replace('<button type="linked" name="trip.scrap.trip_id"', '<button type="linked" hide_empty="1" name="trip.scrap.trip_id"')
  const scraps = async (counts) => {
    const it = await openForm({ arch, counts })
    const there = Boolean(find(it.root, (node) => node.tag === 'div' && node.children?.some((child) => said(child).includes('Scrap'))))
    app.unmount()
    app = null
    return there
  }
  const moves = { count: 3, more: false }
  assert.equal(await scraps({ 'trip.move.trip_id': moves, 'trip.scrap.trip_id': { count: 0, more: false } }), false)
  assert.equal(await scraps({ 'trip.move.trip_id': moves }), false) // not counted yet, or refused
  assert.equal(await scraps({ 'trip.move.trip_id': moves, 'trip.scrap.trip_id': { count: 2, more: false } }), true)
})

test('those that count no records wait in More, however much room there is; a quantity stays at zero too', async () => {
  const it = await openForm({ counts: { 'trip.move.trip_id': { count: 2, more: false }, 'trip.scrap.trip_id': { count: 0, more: false } }, values: { name: 'WH/1', state: 'done', trips: 0, on_hand: 0 }, arch: FORM.replace('<button type="object" name="begin"', '<button type="action" name="15"><field name="on_hand" widget="statinfo"/></button>$&') })
  assert.deepEqual(it.words(), ['2 Moves', '0.00 On Hand', 'New Trip'])
  const more = find(it.root, (node) => node.tag === 'button' && said(node).startsWith('More'))
  assert.equal(said(more), 'More +2')
  more.given.onClick()
  await nextTurn()
  assert.deepEqual(find(it.root, (node) => node.tag === 'drop').children.filter((one) => one.tag === 'button').map(said), ['Scrap 0', 'Trips 0'])
})

test('on a phone and in a window they are a row that keeps them all', async () => {
  device.phone = true
  const phone = await openForm()
  assert.deepEqual(phone.words(), ['Moves', 'Scrap', '4 Trips', 'New Trip'])
  app.unmount()
  device.phone = false
  const inWindow = await openForm({ inWindow: true })
  assert.deepEqual(inWindow.words(), ['Moves', 'Scrap', '4 Trips', 'New Trip'])
})

test('what the server refuses to count leaves the words alone', async () => {
  const it = await openForm({ refuse: true })
  assert.equal(it.asked.length, 1)
  assert.deepEqual(it.words(), ['Moves', 'Scrap', '4 Trips', 'New Trip'])
})

test('a press opens the records linked, narrowed to what was counted; in a window it closes it with them', async () => {
  const kept = { 9: { id: 9, name: 'All Moves', res_model: 'trip.move', view_mode: ['list', 'form'], views: [], defaults: { default_kind: 'x' } }, 12: { id: 12, name: 'Scrap', res_model: 'trip.scrap', view_mode: ['list'], views: [] } }
  api.action = async (id) => kept[id]
  const it = await openForm()
  const smart = smartOf(app._instance.subTree)
  await smart.press(smart.entries[0])
  await waitUntil(() => globalThis.location.hash)
  const query = new URLSearchParams(globalThis.location.hash.split('?')[1])
  assert.ok(globalThis.location.hash.startsWith('#/a/6/5/t/9?'), globalThis.location.hash)
  assert.deepEqual([JSON.parse(query.get('d')), query.get('dn'), query.get('f')], [[['trip_id', '=', 5]], 'Trip: WH/1', '-'])
  assert.deepEqual(insteadIn(Object.fromEntries(query)).defaults, { default_kind: 'x', default_trip_id: 5 })
  globalThis.location.hash = ''
  await smart.press(smart.entries[1])
  await waitUntil(() => globalThis.location.hash)
  assert.ok(globalThis.location.hash.startsWith('#/a/6/5/t/12'), 'the action its view named, which is made for one record')
  assert.ok(!globalThis.location.hash.includes('d='))
  app.unmount()
  const inWindow = await openForm({ inWindow: true })
  const inside = smartOf(app._instance.subTree)
  await inside.press(inside.entries[0])
  await waitUntil(() => inWindow.done.length)
  assert.equal(inWindow.done[0].id, 9)
  assert.deepEqual(inWindow.done[0].within, [['trip_id', '=', 5]])
  assert.equal(it.done.length, 0)
})

test('a tree is followed down, one of several links is not set on a new record, and a model without an action is listed by its name', async () => {
  const below = await linkedAction({ name: 'sale.order.partner_id', follows: 'child_of' }, 7, 'Acme')
  assert.deepEqual([below.id, below.within, below.withinName, below.defaults], ['sale.order', [['partner_id', 'child_of', 7]], 'Acme', { default_partner_id: 7 }])
  const many = await linkedAction({ name: 'project.task.tag_ids', follows: 'in', 'link-string': 'Tags' }, 7, 'Late')
  assert.deepEqual([many.within, many.withinName, many.defaults], [[['tag_ids', 'in', [7]]], 'Tags: Late', {}])
  const route = leadsTo({ ...below, view_mode: ['form'] }, { trail: { action: 6, record: 7, links: [], from: null }, id: 7 })
  assert.equal(route.query.d, undefined, 'a form shows one record: nothing to narrow')
})

test('its picture is the one its view names, else the one of the app that lists the records, else a plain one', () => {
  const pictureOf = (xml) => {
    const root = {}
    const drawn = createApp({ render: () => h(parts.StatIcon, { node: parseXml(xml) }) })
    drawn.component('AppIcon', parts.AppIcon)
    drawn.mount(root)
    return find(root, (node) => ['app', 'svg'].includes(node.tag))
  }
  state.menus = [{ id: 3, name: 'Sales', children: [{ id: 4, name: 'Orders', action: { id: 9, res_model: 'sale.order' }, children: [] }] }]
  assert.equal(said(pictureOf('<button type="linked" name="sale.order.partner_id"/>')), 'Sales')
  assert.equal(pictureOf('<button type="linked" name="sale.order.partner_id" icon="fa-truck"/>').tag, 'svg')
  assert.equal(pictureOf('<button type="linked" name="stock.move.partner_id"/>').tag, 'svg')
  assert.equal(pictureOf('<button type="action" name="9"/>').tag, 'svg')
  state.menus = []
})
