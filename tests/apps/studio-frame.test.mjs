// Tests the frame of the Studio (apps/studio/editor/src/Frame.vue) while another screen is on its way, and the history beside it: a
// dialog that was opened over one screen must not be there for the next, and nothing is said to be done that was not. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-frame.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { inTurn } from '../../client/src/shared/in-turn.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const vue = new URL('../../client/node_modules/vue/index.mjs', import.meta.url).href
const { reactive } = await import(vue)
const nothing = moduleOf('export default {}')
// setup() is run without a page around it: what waits for the page is done at once.
const mounted = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => { globalThis.began = work() }\nexport const onBeforeUnmount = () => {}`)
const texts = moduleOf('export const t = (words) => words')
const store = moduleOf(`export const state = {}
export const [answer, begin, setTheme] = [() => {}, async () => {}, () => {}]
export const notify = (words) => globalThis.said.push(words)
export const attempt = async (work) => { try { return await work() } catch (problem) { notify(problem.message) } }`)
const stubs = {
  vue: mounted,
  '@client/server/api.js': moduleOf('export const session = { user: {}, theme: "dark" }'),
  '@client/shared/DialogBox.vue': nothing,
  '@client/shared/focus.js': moduleOf('export const focus = {}'),
  '@client/shared/format.js': moduleOf('export const formatValue = String'),
  '@client/shared/in-turn.js': new URL('../../client/src/shared/in-turn.js', import.meta.url).href,
  '@client/shared/store.js': store,
  '@client/shared/texts.js': texts,
  './HistoryDialog.vue': nothing,
  './PublishDialog.vue': nothing,
  './kit/StudioIcon.vue': nothing,
  './kit/own-side.js': moduleOf('export const giveSide = (open) => { globalThis.openSide = open }\nexport const useSide = () => globalThis.openSide()'),
  './way-back.js': moduleOf('export const forgetPlace = () => {}\nexport const placeBefore = () => "/"'),
  './sides.js': moduleOf('export const readSides = async () => globalThis.sides\nexport const startSide = (one) => one.start()'),
}
const load = (name) => loadComponent(new URL(`../../apps/studio/editor/src/${name}`, import.meta.url), stubs)
const gate = () => {
  const made = {}
  made.passed = new Promise((open) => {
    made.open = open
  })
  return made
}
const settle = () => new Promise((done) => {
  setTimeout(done, 5)
})
const sideOf = (more = {}) => {
  const side = reactive({ address: '', title: '', tabs: [], tab: '', draft: { ready: false, waiting: false, keep: async () => true }, ...more })
  side.open = async (address) => {
    side.address = address
    side.draft.ready = true
  }
  return side
}
const heard = new Map()
// The person follows a link, or presses Back.
const goTo = (hash) => {
  globalThis.location.hash = hash
  heard.get('hashchange')()
}
beforeEach(() => {
  globalThis.said = []
  globalThis.document = {}
  globalThis.location = { hash: '#/screens/1' }
  globalThis.addEventListener = (name, work) => heard.set(name, work)
})

test('a dialog opened while another screen is on its way goes with the screen it was opened for', async () => {
  const held = gate()
  const [screens, pages] = [sideOf(), sideOf()]
  globalThis.sides = [{ key: 'screens', side: screens, start: async () => {} }, { key: 'site', side: pages, start: async () => {} }]
  const frame = (await load('Frame.vue')).setup({}, {})
  await globalThis.began
  assert.deepEqual([frame.open.value, frame.side.value === screens, globalThis.openSide() === screens], [true, true, true])
  screens.draft.keep = () => held.passed
  goTo('#/site/2')
  await settle()
  frame.dialog.value = 'publish'
  held.open()
  await settle()
  assert.deepEqual([frame.dialog.value, frame.current.value, frame.side.value === pages, pages.address, screens.address], ['', 'site', true, '2', '1'])
})

test('what is changed while the changes before it are being kept is kept as well before another screen is opened', async () => {
  const sending = gate()
  const drawing = gate()
  const seen = []
  const screens = sideOf()
  let drawn = Promise.resolve()
  screens.settled = () => drawn
  globalThis.sides = [{ key: 'screens', side: screens, start: async () => {} }]
  const frame = (await load('Frame.vue')).setup({}, {})
  await globalThis.began
  screens.draft.keep = async () => {
    seen.push('keep')
    await (seen.length === 1 ? sending.passed : null)
  }
  goTo('#/screens/2')
  await settle()
  drawn = drawing.passed.then(() => seen.push('drawn')) // a change the server has not drawn yet, so it is not in the draft
  sending.open()
  await settle()
  assert.deepEqual([seen, screens.address], [['keep'], '1'])
  drawing.open()
  await settle()
  assert.deepEqual([seen, screens.address, frame.open.value], [['keep', 'drawn', 'keep'], '2', true])
})

test('while a side is being made there is none to choose from under its name', async () => {
  const held = gate()
  const screens = sideOf()
  const site = { key: 'site', side: null }
  site.start = async () => {
    await held.passed
    site.side = sideOf()
  }
  globalThis.sides = [{ key: 'screens', side: screens, start: async () => {} }, site]
  const frame = (await load('Frame.vue')).setup({}, {})
  await globalThis.began
  goTo('#/site/2')
  await settle()
  assert.deepEqual([frame.current.value, frame.side.value], ['site', null])
  held.open()
  await settle()
  assert.deepEqual([frame.side.value.address, frame.open.value], ['2', true])
})

test('a version that was not brought back is not said to be the draft now', async () => {
  const events = []
  const asked = []
  const answers = [false, undefined]
  globalThis.openSide = () => ({ draft: { bringBack: async (number) => asked.push(number) && answers.shift() } })
  const history = (await load('HistoryDialog.vue')).setup({}, { emit: (name) => events.push(name) })
  const [part] = history.parts.value
  await history.bringBack(part, 3)
  assert.deepEqual([asked, events, globalThis.said], [[3], [], []])
  await history.bringBack(part, 4)
  assert.deepEqual([asked, events, globalThis.said.length], [[3, 4], ['close'], 1])
})

test('a new filter whose fields cannot be read says so', async () => {
  const filter = await loadComponent(new URL('../../apps/studio/editor/src/screens/NewFilter.vue', import.meta.url), {
    vue,
    '@client/search/RuleGroup.vue': nothing,
    '@client/search/conditions.js': moduleOf('export const [domainOf, groupIsWhole, newGroup, newRule, searchableFields, wordsOf] = [null, () => false, () => ({ rules: [] }), (one) => one, (all) => all, null]'),
    '@client/server/api.js': moduleOf('export const api = {}'),
    '@client/shared/DialogBox.vue': nothing,
    '@client/shared/exchange.js': moduleOf('export const fieldsOf = (model) => globalThis.fieldsOf(model)'),
    '@client/shared/focus.js': stubs['@client/shared/focus.js'],
    '@client/shared/store.js': store,
    '@client/shared/texts.js': texts,
    '../kit/own-side.js': stubs['./kit/own-side.js'],
  })
  globalThis.openSide = () => ({ model: 'res.partner' })
  globalThis.fieldsOf = () => Promise.reject(new Error('no connection'))
  filter.setup({}, {})
  await settle()
  assert.deepEqual(globalThis.said, ['no connection'])
  globalThis.fieldsOf = async (model) => [{ name: model }]
  const { fields, group } = filter.setup({}, {})
  await settle()
  assert.deepEqual([fields.value, group.rules], [[{ name: 'res.partner' }], [{ name: 'res.partner' }]])
})

test('every part of a screen that is arranged is drawn with the side the frame gave once', async () => {
  globalThis.document = { documentElement: { dataset: {} }, activeElement: null }
  globalThis.Node = { ELEMENT_NODE: 1 }
  globalThis.MutationObserver = function MutationObserver() {
    return { observe() {}, disconnect() {} }
  }
  const { pageWith } = await import('./drawn-part.mjs')
  const { useParts } = await import('@client/parts.js')
  const { parseXml } = await import('@client/views/xml.js')
  const { whereabouts } = await import('../../apps/studio/editor/src/screens/homes.js')
  const { side } = await import('../../apps/studio/editor/src/screens/side.js')
  const part = async (path) => (await import(new URL(`../../apps/studio/editor/src/${path}`, import.meta.url).href)).default
  const [Canvas, Add, Edit, Figure, History, Publish, Filter] = await Promise.all(['screens/ScreenCanvas.vue', 'screens/AddToScreen.vue', 'screens/ScreenEdit.vue', 'screens/FigureEdit.vue', 'HistoryDialog.vue', 'PublishDialog.vue', 'screens/NewFilter.vue'].map(part))
  // A side that shows this screen, as if it was opened.
  const showing = (kind, view) => {
    const screen = side()
    const shipped = parseXml(view)
    const fields = { name: { name: 'name', type: 'char', label: 'Name', searchable: true, sortable: true }, city: { name: 'city', type: 'char', label: 'City', searchable: true, sortable: true } }
    Object.assign(screen.draft, { thing: 1, content: [], published: { number: 0, content: [] }, ready: true })
    return Object.assign(screen, { kind, kinds: [], model: 'res.partner', fields, record: { id: 0, values: {} }, action: { id: 1 }, views: {}, shipped, arch: shipped, now: whereabouts(shipped, []), address: '1' })
  }
  const form = showing('form', '<form><sheet><group><field name="name"/></group></sheet></form>')
  assert.match(await pageWith(Canvas, form, useParts), /st-glass/u)
  assert.match(await pageWith(Add, form), /City/u)
  assert.match(await pageWith(Edit, form), /Nothing picked yet/u)
  form.pick(form.nodeOf({ tag: 'field', name: 'name', nth: 1 }))
  assert.match(await pageWith(Edit, form), /Who sees it/u)
  assert.match(await pageWith(History, form), /Nothing was published here yet/u)
  assert.match(await pageWith(Publish, form), /A note for the history/u)
  const search = showing('search', '<search><field name="name"/></search>')
  assert.match(await pageWith(Canvas, search), /Typed words are looked for in.*Name/su)
  assert.match(await pageWith(Add, search), /New filter/u)
  globalThis.fetch = () => Promise.reject(new Error('gone'))
  assert.match(await pageWith(Filter, search), /What people see/u)
  await inTurn([['graph', '<graph><field name="city"/></graph>', /One bar for each/u], ['calendar', '<calendar date_start="city"/>', /Begins/u]], async ([kind, view, words]) => {
    assert.match(await pageWith(Figure, showing(kind, view)), words)
  })
})
