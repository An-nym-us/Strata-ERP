// Unit tests of what a method answers with: nothing, a text, or an action the server let through, opened in place of the
// screen or in a window over it with a form of its own; and of that form: its values, its buttons, and what closing it does.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { h, nextTick, proxyRefs } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { RUNNING_ADDRESSES } from './running-addresses.js'
import { inTurn } from '../src/shared/in-turn.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
globalThis.window = { addEventListener() {}, removeEventListener() {}, getComputedStyle: () => unmoving }
globalThis.requestAnimationFrame = (then) => setImmediate(then)
globalThis.location = { hash: '', assign: (address) => (globalThis.location.gone = address) }

const { api } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')
const { followAction, openKept } = await import('../src/shared/actions.js')
const { insteadIn, listQuery, queryAbove, trailOf, wayBack } = await import('../src/shared/trail.js')

const moduleOf = (code) => `data:text/javascript;base64,${Buffer.from(code).toString('base64')}`
const router = moduleOf(`
  import { reactive } from '${import.meta.resolve('vue')}'
  export const route = reactive({ query: {}, path: '/a/6/12' })
  export const RouterLink = {}
  export const useRoute = () => route
  export const useRouter = () => ({ replace: async () => {}, push: async () => {} })
  export const onBeforeRouteLeave = () => { route.guarded = true }
  export const onBeforeRouteUpdate = () => {}
`)
const { route } = await import(router)
const RealForm = await partOf('../src/forms/FormView.vue', { 'vue-router': router })
// The form a window draws, and what its setup() gave: the window itself is shown no more of it than the form exposes.
let drawnForm = null
const FormView = {
  ...RealForm,
  setup(props, context) {
    const given = RealForm.setup(props, context)
    drawnForm = proxyRefs(given)
    return given
  },
}
const ActionWindow = await partOf('../src/app/ActionWindow.vue', { 'vue-router': router })
const FormNode = await partOf('../src/forms/FormNode.vue')
const DialogBox = { props: { title: String }, emits: ['close'], setup: (props, { slots }) => () => h('div', [props.title, slots.default()]) }

const FIELDS = [
  { name: 'reason', label: 'Reason', type: 'char' },
  { name: 'note', label: 'Note', type: 'char' },
]
const FOOTER = '<footer><button name="give_back" type="object" string="Return"/><button string="Never mind" special="cancel"/></footer>'
const WITH_FOOTER = `<form><field name="reason"/><field name="note"/>${FOOTER}</form>`

// A server with the model "return.asked": `kept`, its records; `methods`, what each method answers (or throws).
function serve({ arch = WITH_FOOTER, kept = {}, methods = {}, defaults = {}, transient = true } = {}) {
  const asked = []
  let last = Math.max(0, ...Object.keys(kept).map(Number))
  const answers = {
    get_views: () => ({ fields: FIELDS, may: { create: true, write: true, unlink: true }, transient, views: { form: { id: 3, arch } } }),
    exists: ({ ids }) => ({ ids: ids.filter((id) => id in kept) }),
    default_get: () => ({ values: defaults }),
    read: ({ ids }) => ({ records: ids.filter((id) => id in kept).map((id) => ({ id, ...kept[id] })) }),
    create({ values }) {
      last += 1
      kept[last] = { ...values }
      return { id: last }
    },
    write({ ids, values }) {
      ids.forEach((id) => Object.assign(kept[id], values))
      return {}
    },
    onchange: () => ({ value: {} }),
    new_id: () => ({}),
  }
  api.model = async (model, action, body) => {
    asked.push([action, structuredClone(body)])
    return structuredClone(action.startsWith('call/') ? { result: methods[action.slice(5)](body) } : answers[action](body))
  }
  return { asked, kept, did: (action) => asked.filter(([name]) => name === action).map(([, body]) => body) }
}

let models = 0
const ANSWER = (more = {}) => ({ type: 'ir.actions.act_window', name: 'Return', res_model: `return.asked${(models += 1)}`, view_mode: ['form'], views: [[3, 'form']], target: 'new', res_id: null, context: {}, defaults: {}, domain: [], ...more })

let mounted = null
afterEach(() => {
  mounted?.unmount()
  mounted = null
  state.window = null
  state.message = null
  state.question = null
  globalThis.location.hash = ''
  globalThis.location.gone = ''
})

// Draws the window that is open and gives its form's own state, what is drawn, and what drawing it said.
async function drawWindow() {
  drawnForm = null
  const app = createApp({ setup: () => () => state.window && h(ActionWindow, { key: state.window.key, shown: state.window }) })
  app.config.globalProperties.t = (text) => text
  app.directive('focus', {})
  Object.entries({ FormView, FormNode, DialogBox }).forEach(([name, part]) => app.component(name, part))
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  mounted = app
  const window = () => app._instance.subTree.component
  const form = () => drawnForm
  await waitUntil(() => form() && form().version && !form().form.busy)
  assert.deepEqual(problems(), [])
  return { form: form(), window: window().setupState, said: () => textOf(root).replace(/\s+/gu, ' ').trim() }
}
const button = (form, words) => form.foot[0].children.find((node) => node.attrs.string === words)

test('nothing, or a value of the method\'s own, reads the screen again; a text is shown as well', async () => {
  let reads = 0
  await inTurn([null, undefined, true, false, 0, 7.5, '', [1, 2], {}], (said) => followAction(said, { reload: () => (reads += 1) }))
  assert.equal(reads, 9)
  assert.equal(state.message, null)
  await followAction('Three done', { reload: () => (reads += 1) })
  assert.deepEqual([reads, state.message.text, state.message.kind], [10, 'Three done', 'ok'])
  await followAction('{"type": "ir.actions.act_window", "res_model": "res.users"}', { reload: () => {} }) // a text is only ever a text
  assert.deepEqual([state.window, globalThis.location.hash], [null, ''])
  await followAction({ type: 'ir.actions.act_window_close' }, { reload: () => (reads += 1) })
  assert.equal(reads, 11)
})

test('an address is gone to only when it is safe', async () => {
  await followAction({ type: 'ir.actions.act_url', url: '/help', target: 'self' })
  assert.equal(globalThis.location.gone, '/help')
  await inTurn(RUNNING_ADDRESSES, async (url) => {
    state.message = null
    await followAction({ type: 'ir.actions.act_url', url, target: 'self' })
    assert.deepEqual([globalThis.location.gone, state.message && state.message.kind], ['/help', 'error'], JSON.stringify(url))
  })
})

test('a form that takes the place of the screen opens at once: a new record with its defaults, or the one it names', async () => {
  serve({ kept: { 5: {} } })
  const where = () => trailOf({ name: 'action', params: { action: globalThis.location.hash.slice(4).split('?')[0].split('/')[0], trail: globalThis.location.hash.slice(4).split('?')[0].split('/').slice(1) } })
  const query = () => Object.fromEntries(new URLSearchParams(globalThis.location.hash.split('?')[1]))
  const trail = { action: 6, record: '', links: [], from: null }
  const here = { target: 'current', res_model: 'stock.scrap', views: [[null, 'form']] }
  await followAction(ANSWER({ ...here, defaults: { default_reason: 'Broken & wet' } }), { trail, id: 12, query: { m: '9', q: 'ada' } })
  assert.deepEqual([where().action, where().record, where().from.action, where().from.record], ['stock.scrap', 'new', 6, 12])
  assert.deepEqual(query(), { m: '9', b: 'q=ada', n: '{"reason":"Broken & wet"}' })
  await followAction(ANSWER({ ...here, res_id: 5 }), { trail, id: 12, query: { m: '9' } }) // as through a link: no list in between
  assert.deepEqual([where().action, where().record, where().links], [6, 12, [{ model: 'stock.scrap', id: 5 }]])
  await followAction(ANSWER({ ...here, id: 44, res_id: 5 }), { trail: { ...trail, record: 'new' }, id: 12, query: {} }) // a kept action keeps its place
  assert.deepEqual([where().action, where().record, where().from.record], [44, 5, 12])
  await followAction(ANSWER({ ...here, view_mode: ['list', 'form'], res_ids: [4, 5] }), { query: { m: '9', q: 'ada' } }) // from several records: no one of them
  assert.deepEqual([where().action, where().record, where().from], ['stock.scrap', '', null])
  assert.deepEqual(query(), { m: '9', d: '[["id","in",[4,5]]]', dn: 'Return' })
  // What it gave in place of the action's own stands in the address: its name, views and the list's defaults.
  const said = { name: 'Broken goods', view_mode: ['kanban', 'list'], views: [[9, 'kanban'], [null, 'list']] }
  await followAction(ANSWER({ ...here, ...said, said, defaults: { default_reason: 'Wet' } }), { trail, id: 12, query: { m: '9' } })
  assert.deepEqual([where().action, where().record], ['stock.scrap', ''])
  assert.deepEqual(insteadIn(query()), { ...said, defaults: { default_reason: 'Wet' } })
  assert.equal(query().n, undefined)
  await followAction(ANSWER({ ...here, res_id: 5, views: [[9, 'form']], said: { views: [[9, 'form']] } }), { trail, id: 12, query: {} }) // a form of its own is no link's
  assert.deepEqual([where().action, where().record, insteadIn(query())], ['stock.scrap', 5, { views: [[9, 'form']] }])
  await followAction(ANSWER({ ...here, res_id: 5 })) // from no screen at all
  assert.deepEqual([where().action, where().record], ['stock.scrap', 5])
  assert.equal(state.window, null)
})

test('a record that is gone or hidden opens nothing, and both are told alike', async () => {
  const server = serve()
  let reads = 0
  await inTurn(['new', 'current'], async (target) => {
    state.message = null
    await followAction(ANSWER({ target, res_id: 5 }), { reload: () => (reads += 1) })
    assert.deepEqual([state.window, globalThis.location.hash, state.message.text], [null, '', 'This record no longer exists.'])
  })
  assert.equal(reads, 2)
  assert.deepEqual(server.did('exists'), [{ ids: [5] }, { ids: [5] }])
})

test('a button of type "action" opens its kept action, in a window where that is its target', async () => {
  const server = serve()
  const kept = { 71: ANSWER({ id: 71, context: null, context_text: "{'default_reason': active_id}" }), 72: ANSWER({ id: 72, target: 'current', view_mode: ['list', 'form'] }) }
  api.action = async (id) => kept[id]
  const how = { trail: { action: 6, record: 12, links: [], from: null }, id: 12, query: {} }
  await openKept('71', how)
  assert.deepEqual(state.window.action.context, { default_reason: 12 })
  assert.deepEqual(server.did('get_views'), [{ views: [[3, 'form']] }])
  await openKept('72', how)
  assert.equal(globalThis.location.hash, '#/a/6/12/t/72?b=')
})

test('a window\'s form starts with the action\'s values, and its buttons stand at the foot', async () => {
  serve({ defaults: { note: 'Of the model' } })
  await followAction(ANSWER({ defaults: { default_reason: 'Broken' } }))
  route.guarded = false
  const { form, said } = await drawWindow()
  assert.deepEqual({ ...form.form.values }, { reason: 'Broken', note: 'Of the model' })
  assert.equal(said(), 'Return Return Never mind') // its title, then the footer's buttons once: not in the form as well
  assert.equal(route.guarded, false) // it is no page: leaving the page under it asks nothing of it
  assert.equal(form.form.openLink, null)
})

test('its button saves, calls the method on what was saved, and closes with what that said', async () => {
  const server = serve({ methods: { give_back: () => 'Returned' } })
  let reads = 0
  await followAction(ANSWER({ defaults: { default_reason: 'Broken' } }), { reload: () => (reads += 1) })
  assert.equal(reads, 1) // what the method that asked did already
  const { form } = await drawWindow()
  form.form.setValue('note', 'Wet')
  await form.form.press(button(form, 'Return'))
  assert.deepEqual(server.did('create'), [{ values: { note: 'Wet', reason: 'Broken' }, context: { default_reason: 'Broken' } }])
  assert.deepEqual(server.did('call/give_back'), [{ ids: [1] }])
  assert.deepEqual([state.window, reads, state.message.text], [null, 2, 'Returned'])
})

test('a method that refuses leaves the window as it is, and trying again makes no second record', async () => {
  const server = serve({
    methods: {
      give_back: () => {
        throw new Error('Say how many')
      },
    },
  })
  await followAction(ANSWER())
  const { form } = await drawWindow()
  form.form.setValue('note', 'Wet')
  await form.form.press(button(form, 'Return'))
  assert.equal(state.message.text, 'Say how many')
  assert.ok(state.window)
  await waitUntil(() => !form.form.busy)
  form.form.setValue('note', 'Dry')
  await form.form.press(button(form, 'Return'))
  assert.equal(server.did('create').length, 1)
  assert.deepEqual(server.did('write').map(({ ids, values }) => [ids, values]), [[[1], { note: 'Dry' }]])
})

test('a method may ask on: the next window takes the place of this one, over the same screen', async () => {
  let reads = 0
  const next = ANSWER({ name: 'And how?', defaults: { default_note: 'Second' } })
  serve({ methods: { give_back: () => next } })
  await followAction(ANSWER(), { reload: () => (reads += 1) })
  const first = state.window
  const { form } = await drawWindow()
  await form.form.press(button(form, 'Return'))
  await waitUntil(() => state.window && state.window !== first)
  assert.equal(state.window.action.name, 'And how?')
  assert.notEqual(state.window.key, first.key)
  assert.equal(state.window.how, first.how)
  assert.equal(reads, 2)
})

test('special="cancel" closes and keeps nothing; the cross asks before what was typed is lost', async () => {
  const server = serve()
  let reads = 0
  await followAction(ANSWER({ defaults: { default_reason: 'Broken' } }), { reload: () => (reads += 1) })
  const first = await drawWindow()
  const { form } = first
  let { window } = first
  form.form.setValue('note', 'Wet')
  const asked = window.leave()
  assert.equal(state.question.go, 'Discard')
  state.question.reply(false)
  await asked
  assert.ok(state.window, 'it stays when the person says so')
  await form.form.press(button(form, 'Never mind'))
  assert.deepEqual([state.window, reads, server.did('create').length], [null, 2, 0])
  mounted.unmount()
  await followAction(ANSWER())
  ;({ window } = await drawWindow())
  await window.leave()
  assert.deepEqual([state.window, state.question], [null, null]) // nothing typed, nothing asked
})

test('without a <footer> the foot has Save and Discard; the record it names is changed there', async () => {
  const server = serve({ arch: '<form><field name="reason"/></form>', kept: { 5: { reason: 'Broken' } } })
  await followAction(ANSWER({ res_id: 5 }))
  const { form, said } = await drawWindow()
  assert.equal(said(), 'Return Save Discard')
  form.form.setValue('reason', 'Lost')
  await form.keepAndClose()
  assert.deepEqual([server.kept[5].reason, state.window], ['Lost', null])
})

test('a button for lines ticked saves first, then calls their own model; the window stays unless there is something to open', async () => {
  const next = ANSWER({ name: 'Split' })
  let answer = null
  const server = serve({ kept: { 5: { reason: 'Broken' } }, methods: { split: () => answer } })
  await followAction(ANSWER({ res_id: 5 }))
  const { form } = await drawWindow()
  const node = { attrs: { name: 'split', string: 'Split', confirm: 'Really?' } }
  const refused = form.form.pressLines(node, 'return.line', [3, 1])
  state.question.reply(false)
  await refused
  assert.equal(server.did('call/split').length, 0)
  node.attrs.confirm = ''
  form.form.setValue('note', 'Wet')
  await form.form.pressLines(node, 'return.line', [3, 1])
  assert.equal(server.kept[5].note, 'Wet')
  assert.deepEqual(server.did('call/split'), [{ ids: [3, 1] }])
  assert.equal(state.window.action.name, 'Return')
  const reads = server.did('read').length
  await form.form.pressLines(node, 'return.line', [1])
  await waitUntil(() => server.did('read').length > reads) // what it did to the lines shows
  answer = next
  await form.form.pressLines(node, 'return.line', [1])
  await waitUntil(() => state.window && state.window.action.name === 'Split')
})

test('going to another page closes the window', async () => {
  serve()
  await followAction(ANSWER())
  await drawWindow()
  route.path = '/a/7'
  await nextTick()
  assert.equal(state.window, null)
})

test('what an address says in place of the action is taken only in its right shape, and goes with the list', () => {
  const read = (w) => insteadIn({ w })
  for (const wrong of [undefined, '', '{', '[]', '7', 'null', '{"name": 7}', '{"name": ""}', '{"view_mode": []}', '{"view_mode": "list"}', '{"view_mode": [1]}', '{"views": {}}', '{"views": [["9", "list"]]}', '{"views": [[9]]}', '{"views": [[9, 1]]}', '{"defaults": {"active_test": false}}', '{"defaults": 5}', '{"domain": []}']) {
    assert.deepEqual(read(wrong), {}, String(wrong))
  }
  assert.deepEqual(read('{"name": "A", "defaults": {"default_a": 1, "uid": 1}}'), { name: 'A' }) // defaults count where this page wrote them (form-link.test.js)
  const w = '{"name":"A"}'
  assert.equal(listQuery({ m: '1', w }, { text: 'x' }).w, w)
  const above = { action: 6, record: 12, links: [], from: null }
  const here = { action: 9, record: 44, links: [], from: above }
  assert.equal(wayBack(here, 3, { m: '1', w }).query.w, w) // its own list
  assert.equal(wayBack(here, 1, { m: '1', w, b: 'q=ada' }).query.w, undefined) // the one above had none
  assert.deepEqual(queryAbove({ b: 'q=ada' }), { q: 'ada' })
  assert.deepEqual(queryAbove({}), {})
})

test('what a kept record in a window opens next is for that record, not for the screen under the window', async () => {
  const trail = { action: 6, record: 12, links: [], from: null }
  const leadsTo = async (how) => {
    const shown = ANSWER({ res_id: 7 })
    serve({ transient: false, kept: { 7: { reason: 'Old' } }, methods: { give_back: () => ANSWER({ target: 'current', res_model: 'sale.order', view_mode: ['list'] }) } })
    await followAction(shown, how)
    const { form } = await drawWindow()
    await form.form.press(button(form, 'Return'))
    await waitUntil(() => !state.window && globalThis.location.hash)
    const { hash } = globalThis.location
    mounted.unmount()
    mounted = null
    globalThis.location.hash = ''
    return hash.replaceAll(shown.res_model, 'M')
  }
  assert.equal(await leadsTo({ trail, id: 12, query: { m: '9' } }), '#/a/6/12/m/M/7/t/sale.order?m=9&b=')
  assert.equal(await leadsTo({ trail: { ...trail, record: '' }, id: 12, query: {} }), '#/a/6/12/m/M/7/t/sale.order?b=') // over a list, for one of its records
  assert.equal(await leadsTo({ query: { m: '9', q: 'ada' } }), '#/a/M/7/t/sale.order?m=9&b=')
  assert.equal(await leadsTo({}), '#/a/M/7/t/sale.order?b=')
})
