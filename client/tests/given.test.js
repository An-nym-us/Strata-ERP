// What a part of a screen does when what it was given changes while it is there: it shows the new, or it is made anew by
// whoever draws it, and one that is neither says so at once (for-life.js).
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, nextTick, reactive, shallowReactive } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { moduleOf } from './component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.window = { addEventListener() {}, removeEventListener() {} }
globalThis.location = { hash: '' }
const { parseXml } = await import('../src/views/xml.js')
const { givenForLife } = await import('../src/shared/for-life.js')
const { bugScreen, useDebugScreen } = await import('../src/debug/debug-screen.js')
const { api, session } = await import('../src/server/api.js')
const FormNode = await partOf('../src/forms/FormNode.vue')
session.user = { uid: 2, name: 'Ada' }

const settle = async () => {
  await new Promise((done) => {
    setImmediate(done)
  })
  await nextTick()
}

const classesIn = (node) => [node.given?.class || '', ...(node.children || []).flatMap(classesIn)]

// `part` drawn with `props`, which a test changes as the part above would.
function drawn(part, props, { around = {}, others = {} } = {}) {
  const root = {}
  const app = createApp({ name: 'PageAbove', setup: () => () => h(part, { ...props }) })
  const said = watchDrawing(app)
  Object.entries(around).forEach(([name, value]) => app.provide(name, value))
  Object.entries({ [part.name]: part, ...others }).forEach(([name, one]) => app.component(name, one))
  app.mount(root)
  return { root, said, text: () => textOf(root).replace(/\s+/gu, ' ').trim(), close: () => app.unmount() }
}

test('what a part is given for life may not change under it, and what else it is given may', async () => {
  const heard = []
  const props = shallowReactive({ model: 'one', kind: 'list', title: 'First' })
  let given = null
  const app = createApp({
    name: 'PartOfAScreen',

    setup: () => {
      given = givenForLife(props, 'model', 'kind')
      return () => null
    },
  })
  app.config.errorHandler = (error) => heard.push(error.message)
  app.mount({})
  assert.deepEqual(given, { model: 'one', kind: 'list' })
  props.title = 'Second'
  await nextTick()
  assert.deepEqual(heard, [])
  props.model = 'two'
  await nextTick()
  assert.equal(heard.length, 1)
  assert.match(heard[0], /another model and is still there/u)
  props.kind = 'kanban'
  await nextTick()
  assert.match(heard[1], /another model and kind/u)
  app.unmount()
})

const formOf = (fields, values) => reactive({ model: 'order', fields, values, id: 1, busy: false, locked: false, touched: 0, lines: {}, lineFields: {}, tabs: {}, press() {}, setValue() {}, commit() {} })

test('words the view gives a tone stand in a frame of that tone while there are any', async () => {
  const fields = { warned: { type: 'text', label: 'Warned', readonly: true }, state: { type: 'char', label: 'State', readonly: true } }
  const form = formOf(fields, { warned: 'Over the limit', state: 'draft' })
  const props = shallowReactive({ node: parseXml('<field name="warned" nolabel="1" decoration-warning="state == \'draft\'"/>') })
  const page = drawn(FormNode, props, { around: { form } })
  const frames = () => classesIn(page.root).filter((one) => one.includes('banner'))
  assert.deepEqual(frames(), ['f-wide banner warning'])
  form.values.state = 'sale'
  await settle()
  assert.deepEqual(frames(), [])
  Object.assign(form.values, { state: 'draft', warned: '' })
  await settle()
  assert.deepEqual(frames(), [])
  page.close()
})

test('a form draws the button, the page and the group it is given in place of the ones before', async () => {
  const props = shallowReactive({ node: parseXml('<header><button name="a" type="object" string="Send" class="btn-primary"/></header>') })
  const page = drawn(FormNode, props, { around: { form: formOf({}, {}) } })
  assert.match(page.text(), /Send/u)
  props.node = parseXml('<header><button name="b" type="object" string="Cancel it"/></header>')
  await settle()
  assert.match(page.text(), /Cancel it/u)
  assert.doesNotMatch(page.text(), /Send/u)
  props.node = parseXml('<notebook><page string="Lines"><button name="c" string="Look"/></page><page string="Notes"/></notebook>')
  await settle()
  assert.match(page.text(), /Lines.*Notes.*Look/u)
  assert.deepEqual(page.said(), [])
  page.close()
})

test('a card draws the field it is given in place of the one before', async () => {
  const KanbanNode = await partOf('../src/boards/KanbanNode.vue')
  const FieldValue = { name: 'FieldValue', props: { field: Object, value: null }, setup: (props) => () => h('i', [`${props.field.name}=${props.value}`]) }
  const board = { may: { write: false }, names: { context: {}, uid: 2 }, fields: { name: { name: 'name', type: 'char' }, stage: { name: 'stage', type: 'char' } }, press() {} }
  const props = shallowReactive({ node: parseXml('<field name="name"/>'), record: { id: 1, name: 'Desk', stage: 'New' } })
  const page = drawn(KanbanNode, props, { around: { board }, others: { FieldValue } })
  const before = page.text()
  props.node = parseXml('<field name="stage"/>')
  await settle()
  assert.match(before, /Desk/u)
  assert.match(page.text(), /New/u)
  assert.doesNotMatch(page.text(), /Desk/u)
  page.close()
})

test('a field drawn in the place of another reads, writes and lists its own', async () => {
  const lists = []
  const X2manyList = { name: 'X2manyList', props: { node: Object, field: Object, readonly: Boolean }, setup: (props) => {
    lists.push(props.field.name)
    return () => h('i', [props.field.name])
  } }
  const FieldWidget = await partOf('../src/fields/FieldWidget.vue')
  const fields = { note: { name: 'note', type: 'char' }, line_ids: { name: 'line_ids', type: 'one2many', model: 'line' }, bill_ids: { name: 'bill_ids', type: 'one2many', model: 'bill' } }
  const props = shallowReactive({ node: parseXml('<field name="line_ids"/>') })
  const page = drawn(FieldWidget, props, { around: { form: formOf(fields, { line_ids: [], bill_ids: [] }) }, others: { X2manyList } })
  props.node = parseXml('<field name="bill_ids"/>')
  await settle()
  assert.deepEqual(lists, ['line_ids', 'bill_ids'], 'another list, and not the first one with another name')
  assert.match(page.text(), /bill_ids/u)
  page.close()
})

test('the strip of numbers is the one of the view it stands above', async () => {
  const router = moduleOf('export const useRouter = () => ({ push: async () => {} })')
  const TileStrip = await partOf('../src/boards/TileStrip.vue', { 'vue-router': router })
  api.action = async (id) => ({ id, name: 'Some', res_model: 'order', view_mode: ['list'], views: [], search_view_id: null, domain: [], context: {}, help: '', limit: 80 })
  api.model = async (_model, action) => (action === 'get_views' ? { fields: [], views: {} } : { groups: [[3]] })
  const stripOf = (label) => parseXml(`<list><tiles><tile string="${label}" action="7"/></tiles></list>`)
  const props = shallowReactive({ arch: stripOf('Mine'), names: {} })
  const page = drawn(TileStrip, props)
  await settle()
  assert.match(page.text(), /Mine/u)
  props.arch = stripOf('Everyone')
  await settle()
  await settle()
  assert.match(page.text(), /Everyone/u)
  assert.doesNotMatch(page.text(), /Mine/u)
  page.close()
})

test('the bug menu hears what the screen says of itself, also when that changes, until another screen says something', async () => {
  const action = reactive({ id: 4 })
  const app = createApp({ name: 'ScreenOne', setup: () => useDebugScreen(() => ({ model: 'order', viewType: 'form', actionId: action.id })) || (() => null) })
  app.mount({})
  assert.deepEqual([bugScreen.model, bugScreen.actionId, bugScreen.fields, bugScreen.record], ['order', 4, {}, null])
  action.id = 5
  await nextTick()
  assert.equal(bugScreen.actionId, 5)
  const over = createApp({ name: 'ScreenTwo', setup: () => useDebugScreen({ model: 'line', viewType: 'list' }) || (() => null) })
  over.mount({})
  action.id = 6
  await nextTick()
  assert.deepEqual([bugScreen.model, bugScreen.actionId], ['line', 0], 'the screen under it does not take the menu back')
  over.unmount()
  app.unmount()
})

// Preferences: the words of its fields come with its views, in the language chosen.
test('Preferences is drawn anew in a language only once its words have come in it, and only in the one chosen last', async () => {
  const asked = []
  const store = moduleOf('export const loadViews = () => new Promise((done, fail) => globalThis.__views.push({ done, fail }))')
  globalThis.__views = asked
  const PreferencesScreen = await partOf('../src/people/PreferencesScreen.vue', { '../shared/store.js': store })
  const made = []
  const SettingsView = { name: 'SettingsView', props: { model: String, screens: Object, title: String }, setup: (props) => {
    made.push(props.screens.words)
    return () => h('i', [props.screens.words])
  } }
  session.lang = 'en_US'
  const page = drawn(PreferencesScreen, {}, { others: { SettingsView } })
  asked[0].done({ words: 'English' })
  await settle()
  session.lang = 'nl_NL'
  await settle()
  session.lang = 'fr_FR'
  await settle()
  assert.deepEqual(made, ['English'], 'nothing is made anew with the words of the language before')
  asked[2].done({ words: 'French' })
  await settle()
  asked[1].done({ words: 'Dutch' })
  await settle()
  assert.deepEqual(made, ['English', 'French'])
  session.lang = 'de_DE'
  await settle()
  session.lang = 'fr_FR'
  await settle()
  asked[3].fail(new Error('gone'))
  await settle()
  assert.match(page.text(), /French/u, 'a language left meanwhile puts nothing away')
  session.lang = 'en_US'
  await settle()
  asked[5].fail(new Error('The server is away'))
  await settle()
  assert.match(page.text(), /The server is away/u)
  page.close()
})
