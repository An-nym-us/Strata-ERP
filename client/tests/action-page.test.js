// Unit tests of what an action opens: one of a form alone its form at once, every other the list or board it names first.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { effectScope, h, nextTick } from 'vue'
import { loadComponent, moduleOf } from './component.js'
import { inTurn } from '../src/shared/in-turn.js'
import { nextTurn } from './waiting.js'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const vueUrl = import.meta.resolve('vue')
const routeStub = moduleOf(
  [
    `import { reactive } from '${vueUrl}'`,
    "export const route = reactive({ path: '', name: 'action', params: { action: '68', trail: [] }, query: {} })",
    'export const replaced = []',
    'export const useRoute = () => route',
    'export const useRouter = () => ({ replace: (target) => replaced.push(target) })',
  ].join('\n'),
)
const storeStub = moduleOf(
  [
    "export const given = { action: {}, arch: '' }",
    'export const loadAction = async (id) => ({ ...given.action, id })',
    "export const bindAction = (action) => ({ ...action, kinds: action.view_mode.filter((kind) => kind !== 'form') })",
    "export const loadActionViews = async () => ({ description: 'Stock Count', form: { attrs: { class: given.arch } } })",
    'export const loadViews = async () => ({})',
    "export const nameOf = () => ''",
  ].join('\n'),
)
const page = await loadComponent(new URL('../src/app/ActionPage.vue', import.meta.url), { 'vue-router': routeStub, '../shared/store.js': storeStub })
const { route, replaced } = await import(routeStub)
const { given } = await import(storeStub)

async function opened({ modes, resId = 0, formClass = '', trail = [], action = '68' }) {
  given.action = { id: 68, name: 'Asked', res_model: 'some.question', view_mode: modes, res_id: resId }
  given.arch = formClass
  replaced.length = 0
  route.params = { action, trail }
  route.path = `/a/${action}/${trail.join('/')}`
  const scope = effectScope()
  const shown = scope.run(() => page.setup())
  await nextTick()
  await nextTurn()
  scope.stop()
  return { loaded: shown.loaded.value, sent: replaced.map((target) => target.params.trail) }
}

test('an action of a form alone opens a new record in it, or the record it names', async () => {
  assert.deepEqual(await opened({ modes: ['form'] }), { loaded: null, sent: [['new']] })
  assert.deepEqual((await opened({ modes: ['form'], resId: 5 })).sent, [['5']])
})

test('a list, the settings and a form that is open already stay where they are', async () => {
  await inTurn([{ modes: ['list', 'form'] }, { modes: ['form'], formClass: 'oe_form_configuration' }, { modes: ['form'], trail: ['new'] }], async (one) => {
    const { loaded, sent } = await opened(one)
    assert.deepEqual(sent, [])
    assert.ok(loaded)
  })
})

test('an address that names a model is called what the model is called, an action by its own name', async () => {
  assert.equal((await opened({ modes: ['list'], action: 'stock.count' })).loaded.action.name, 'Stock Count')
  assert.equal((await opened({ modes: ['list'] })).loaded.action.name, 'Asked')
})

test('a link with other values for a new record makes another screen, and what a screen says of itself does not', async () => {
  const { sameScreen } = await import('../src/shared/trail.js')
  route.query = { n: 'one' }
  const { loaded } = await opened({ modes: ['list', 'form'], trail: ['new'] })
  route.query = { n: 'two', m: '3' }
  const { loaded: other } = await opened({ modes: ['list', 'form'], trail: ['new'] })
  route.query = {}
  assert.ok(loaded.shown && other.shown)
  assert.notEqual(loaded.screen, other.screen)
  const at = (query, path = '/a') => ({ path, query })
  assert.deepEqual([[{}, { m: '3' }], [{ n: '1' }, { n: '1', v: 'list' }], [{ n: '1' }, {}], [{ w: '1' }, {}]].map(([one, two]) => sameScreen(at(one), at(two))), [true, true, false, false])
  assert.equal(sameScreen(at({}), at({}, '/b')), false)
})

const settled = async () => {
  await new Promise((done) => {
    setImmediate(done)
  })
  await nextTick()
}

// The view of one screen reads the search in the address, so it is never drawn anew for the address of the next.
test('until the next action has arrived the view of the one before stays', async () => {
  given.action = { name: 'Asked', res_model: 'some.question', view_mode: ['pivot', 'list'], res_id: 0 }
  Object.assign(route, { params: { action: '68', trail: [] }, path: '/a/68/', query: { v: 'pivot' } })
  const scope = effectScope()
  const shown = scope.run(() => page.setup())
  await settled()
  assert.equal(shown.kind.value, 'pivot')
  Object.assign(route, { params: { action: '69', trail: [] }, path: '/a/69/', query: { v: 'list' } })
  assert.deepEqual([shown.loaded.value.action.id, shown.kind.value], [68, 'pivot'])
  await settled()
  assert.deepEqual([shown.loaded.value.action.id, shown.kind.value], [69, 'list'])
  Object.assign(route, { query: { v: 'pivot' } })
  assert.equal(shown.kind.value, 'pivot')
  scope.stop()
  route.query = {}
})

// The page as it is drawn, with a server that answers when the test says so; `made`, the lists it drew, each with its action.
async function pageOf() {
  const asked = []
  globalThis.__actions = asked
  const slow = moduleOf([
    "export const loadAction = (id) => new Promise((done, fail) => globalThis.__actions.push({ id, done, fail }))",
    "export const bindAction = (action) => ({ ...action, kinds: ['list'] })",
    'export const loadActionViews = async (action) => ({ of: action.res_model, form: { attrs: {} } })',
    'export const loadViews = async () => ({})',
    "export const nameOf = () => ''",
  ].join('\n'))
  const ActionPage = await partOf('../src/app/ActionPage.vue', { 'vue-router': routeStub, '../shared/store.js': slow })
  const made = []
  const ListView = { props: { action: Object, screens: Object, kind: String, trail: Object, crumbs: Array }, setup: (props) => {
    made.push({ action: props.action, screens: props.screens })
    return () => h('i', [props.action.name])
  } }
  const root = {}
  const app = createApp(ActionPage)
  app.component('ListView', ListView)
  watchDrawing(app)
  app.mount(root)
  const go = async (action, query = {}) => {
    Object.assign(route, { params: { action, trail: [] }, path: `/a/${action}`, query })
    await settled()
  }
  const answer = async (at, name) => {
    asked[at].done({ id: Number(asked[at].id), name, res_model: name.toLowerCase(), view_mode: ['list'] })
    await settled()
  }
  return { asked, made, go, answer, text: () => textOf(root).trim(), close: () => app.unmount() }
}

test('an action changed by its address is drawn once, with what it has become and not with what it was', async () => {
  Object.assign(route, { params: { action: '7', trail: [] }, path: '/a/7', query: {} })
  const drawn = await pageOf()
  await drawn.answer(0, 'Orders')
  await drawn.go('7', { w: JSON.stringify({ name: 'Late orders' }) })
  assert.equal(drawn.made.length, 1, 'the list before stands until the next has come')
  await drawn.answer(1, 'Orders')
  assert.deepEqual(drawn.made.map(({ action }) => action.name), ['Orders', 'Late orders'])
  drawn.close()
})

test('a screen left before it came changes nothing on the one that was gone back to, whether it comes or not', async () => {
  Object.assign(route, { params: { action: '7', trail: [] }, path: '/a/7', query: {} })
  const drawn = await pageOf()
  await drawn.answer(0, 'Orders')
  await drawn.go('8')
  await drawn.go('7')
  assert.equal(drawn.asked.length, 2, 'what is on the screen is not asked for again')
  drawn.asked[1].fail(new Error('You may not see this'))
  await settled()
  assert.equal(drawn.text(), 'Orders')
  await drawn.go('9')
  drawn.asked[2].fail(new Error('You may not see this'))
  await settled()
  assert.equal(drawn.text(), 'You may not see this')
  await drawn.go('7')
  await drawn.answer(3, 'Orders')
  assert.equal(drawn.text(), 'Orders')
  assert.equal(drawn.made.length, 2)
  drawn.close()
})
