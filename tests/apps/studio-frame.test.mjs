// Tests the frame of the Studio (apps/studio/editor/src/Frame.vue) while another screen is on its way, and the history beside it: a
// dialog that was opened over one screen must not be there for the next, and nothing is said to be done that was not. And what a side may
// ask of the frame, or leave out: its panel seen, a wide window to choose in, help, a first look around. And that the address and the
// browser's tab say what is open, also after it was deleted. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-frame.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { createApp, nodeOf, partOf } from '../../client/tests/drawing.js'
import { inTurn } from '../../client/src/shared/in-turn.js'

let shown = null // the tours this browser knows
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: (key) => (key === 'studio.shown' ? shown : null), setItem: (_key, value) => (shown = value) } })
const vue = new URL('../../client/node_modules/vue/index.mjs', import.meta.url).href
const { nextTick, reactive } = await import(vue)
const nothing = moduleOf('export default {}')
// setup() is run without a page around it: what waits for the page is done at once.
const mounted = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => { globalThis.began = work() }\nexport const onBeforeUnmount = () => {}`)
const texts = moduleOf('export const t = (words) => words')
const store = moduleOf(`export const state = {}
export const [answer, begin, setTheme] = [() => {}, async () => {}, () => {}]
export const notify = (words) => globalThis.said.push(words)
export const sure = async () => true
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
  './HelpDialog.vue': nothing,
  './HistoryDialog.vue': nothing,
  './PublishDialog.vue': nothing,
  './TourStrip.vue': nothing,
  './kit/NeedLines.vue': nothing,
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
// The address is another one, of which the browser tells a moment later.
const moveTo = (hash) => {
  globalThis.location.hash = hash
}
// The person follows a link, or presses Back.
const goTo = (hash) => {
  moveTo(hash)
  heard.get('hashchange')()
}
beforeEach(() => {
  shown = null
  globalThis.said = []
  globalThis.document = {}
  globalThis.location = { hash: '#/screens/1' }
  globalThis.addEventListener = (name, work) => heard.set(name, work)
  globalThis.matchMedia = () => ({ matches: false, addEventListener() {} })
  globalThis.ResizeObserver = function ResizeObserver() {
    Object.assign(this, { observe() {}, disconnect() {} })
  }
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

// The frame with one side open, or several, and a way to press a key on the page.
async function openFrame(...sides) {
  globalThis.sides = sides.map((side, nth) => ({ key: ['screens', 'site'][nth], side, start: async () => {} }))
  const frame = (await load('Frame.vue')).setup({}, {})
  await globalThis.began
  const press = (key, on = '', more = {}) => {
    const event = { key, target: { closest: (what) => (on && what.includes(on) ? {} : null) }, isTaken: false, preventDefault: () => (event.isTaken = true), ...more }
    heard.get('keydown')(event)
    return event.isTaken
  }
  return { frame, press }
}

test('a folded panel opens when its side asks for it, and not because another side is open', async () => {
  const [screens, site] = [sideOf(), sideOf({ panelAsked: 0 })]
  const { frame } = await openFrame(screens, site)
  goTo('#/site/1')
  await settle()
  frame.folded.value = true
  site.panelAsked += 1
  await settle()
  assert.equal(frame.folded.value, false)
  frame.folded.value = true
  goTo('#/screens/1')
  await settle()
  goTo('#/site/1')
  await settle()
  assert.deepEqual([frame.current.value, frame.folded.value], ['site', true])
})

test('a side is given the way to its picker, and one that knows of nothing new is as it was', async () => {
  const seen = []
  const screens = sideOf({ key: (event) => seen.push(event.key) && event.key === 'Delete' })
  const { frame, press } = await openFrame(screens)
  assert.deepEqual([press('Delete'), press('x'), seen, frame.dialog.value, frame.folded.value], [true, false, ['Delete', 'x'], '', false])
  screens.askPick()
  assert.equal(frame.dialog.value, 'pick')
  assert.deepEqual([press('Delete'), seen.length], [false, 2], 'the picker has the keys now')
})

test('the question mark opens the help, but not where somebody types or something else is open', async () => {
  const seen = []
  const screens = sideOf({ key: (event) => seen.push(event.key) })
  const { frame, press } = await openFrame(screens)
  assert.deepEqual([press('?', 'textarea'), press('?', 'select'), press('?', '.dialog'), frame.dialog.value], [false, false, false, ''])
  screens.question = true
  assert.deepEqual([press('?'), frame.dialog.value], [false, ''])
  screens.question = false
  assert.deepEqual([press('?'), frame.dialog.value, seen], [true, 'help', []])
  frame.dialog.value = 'history'
  assert.deepEqual([press('?'), frame.dialog.value], [false, 'history'])
})

const HELP = { tour: { key: 'site', steps: [{ title: 'Look', words: 'Look here.', at: '.here' }, { title: 'Type', words: 'Type here.', at: '.here' }] } }

test('who is shown around is so until another side is opened, not only another thing', async () => {
  shown = '["site"]'
  const { frame } = await openFrame(sideOf({ help: HELP, looking: true }), sideOf())
  assert.equal(frame.tour.isOn, false)
  frame.dialog.value = 'help'
  frame.showAround()
  assert.deepEqual([frame.dialog.value, frame.tour.isOn, frame.side.value.looking], ['', true, false], 'what is shown stands on the page that is arranged')
  goTo('#/screens/2')
  await settle()
  assert.equal(frame.tour.isOn, true)
  goTo('#/site/1')
  await settle()
  goTo('#/screens/2')
  await settle()
  assert.equal(frame.tour.isOn, false)
})

test('the tour comes once something was chosen, never over a window', async () => {
  moveTo('#/screens')
  const side = sideOf({ help: HELP })
  const { frame } = await openFrame(side)
  assert.deepEqual([frame.dialog.value, frame.tour.isOn, shown], ['pick', false, null])
  frame.chosen('1')
  heard.get('hashchange')()
  await settle()
  assert.deepEqual([frame.dialog.value, frame.open.value, frame.tour.isOn, shown], ['', true, true, '["site"]'])
})

test('a first look around waits for a menu of the side, for the preview, and for the draft of another window', async () => {
  await inTurn(['question', 'looking', 'elsewhere'], async (what) => {
    shown = null
    const side = sideOf({ help: HELP })
    const { frame } = await openFrame(side, sideOf())
    frame.tour.leave()
    shown = null
    const isWaiting = (is) => (what === 'elsewhere' ? (side.draft.elsewhere = is) : (side[what] = is))
    isWaiting(true)
    await settle()
    assert.deepEqual([frame.tour.isOn, shown], [false, null], what)
    isWaiting(false)
    await settle()
    assert.equal(frame.tour.isOn, true, what)
  })
})

test('what is deleted in the window to choose in is gone from the address and from the tab, and back where it stays', async () => {
  const replaced = []
  globalThis.history = { replaceState: (_state, _title, hash) => replaced.push(globalThis.location.hash = hash) }
  const site = sideOf({ title: 'Bikes' })
  const { frame } = await openFrame(site)
  assert.equal(globalThis.document.title, 'Bikes · Studio')
  site.askPick()
  Object.assign(site, { address: '', title: '' })
  await nextTick()
  assert.deepEqual([replaced, globalThis.document.title], [['#/screens'], 'Studio'])
  Object.assign(site, { address: 'a b', title: 'Bikes' })
  await nextTick()
  assert.deepEqual([replaced.at(-1), globalThis.document.title], ['#/screens/a%20b', 'Bikes · Studio'])
  site.title = 'Bicycles'
  await nextTick()
  assert.equal(globalThis.document.title, 'Bicycles · Studio', 'it was given another name')
  frame.chosen('2')
  heard.get('hashchange')()
  await settle()
  assert.deepEqual([site.address, replaced.length, globalThis.location.hash], ['2', 2, '#/screens/2'], 'what is opened changes the address itself')
})

test('a side that deletes elsewhere and changes the address itself still leads to the window to choose in', async () => {
  const replaced = []
  globalThis.history = { replaceState: (...given) => replaced.push(given) }
  const board = sideOf({ title: 'Sales' })
  const { frame } = await openFrame(board)
  Object.assign(board, { address: '', title: '' })
  goTo('#/screens')
  await settle()
  assert.deepEqual([frame.dialog.value, replaced, globalThis.document.title], ['pick', [], 'Studio'])
})

test('the tab keeps its name while another thing is on its way, and a side that is opened leaves the address alone', async () => {
  const held = gate()
  const replaced = []
  globalThis.history = { replaceState: (...given) => replaced.push(given) }
  const [screens, site] = [sideOf({ title: 'Orders' }), sideOf()]
  const { frame } = await openFrame(screens, site)
  site.open = async (address) => {
    await held.passed
    Object.assign(site, { address, title: 'Bikes' })
    site.draft.ready = true
  }
  goTo('#/site/2')
  await settle()
  assert.deepEqual([frame.opening.value, globalThis.document.title], [true, 'Orders · Studio'])
  held.open()
  await settle()
  assert.deepEqual([globalThis.document.title, replaced], ['Bikes · Studio', []])
})

test('where the address went on while something was opened is not taken back, whatever window is open', async () => {
  const held = gate()
  const replaced = []
  globalThis.history = { replaceState: (...given) => replaced.push(given) }
  moveTo('#/screens')
  const screens = { key: 'screens', side: null }
  screens.start = async () => {
    await held.passed
    screens.side ||= sideOf()
  }
  globalThis.sides = [screens]
  const frame = (await load('Frame.vue')).setup({}, {})
  await settle()
  moveTo('#/screens/2')
  held.open()
  await globalThis.began
  assert.deepEqual([frame.dialog.value, replaced], ['pick', []])
  const opened = gate()
  const { open } = screens.side
  screens.side.open = async (address) => {
    await opened.passed
    return open(address)
  }
  heard.get('hashchange')()
  await settle()
  screens.side.askPick()
  moveTo('#/screens/3')
  opened.open()
  await settle()
  assert.deepEqual([screens.side.address, frame.dialog.value, replaced], ['2', 'pick', []])
  heard.get('hashchange')()
  await settle()
  assert.deepEqual([screens.side.address, frame.dialog.value], ['3', ''])
})

// The whole frame drawn with this side open; what windows it opens is told to `boxes`. Gives the first of its elements that fits.
async function drawFrame(side) {
  globalThis.sides = [{ key: 'screens', side, start: async () => {} }]
  const app = createApp(await partOf(new URL('../../apps/studio/editor/src/Frame.vue', import.meta.url).href, stubs))
  const { bar, blank, box, help, strip } = await import(moduleOf(`import { h } from '${vue}'
export const blank = Object.freeze({ inheritAttrs: false, render: () => null })
export const bar = { emits: ['ask'], render() { globalThis.askFrame = (what) => this.$emit('ask', what) } }
export const box = { inheritAttrs: false, props: { title: String, wide: Boolean }, render() { globalThis.boxes.push([this.title, Boolean(this.wide)]) } }
export const help = { inheritAttrs: false, render() { globalThis.boxes.push(['Help']) } }
export const strip = { props: { tour: Object, covered: Boolean }, render() { return h('tour-strip', { at: this.tour.at, covered: this.covered }) } }`))
  ;['StudioIcon', 'HistoryDialog', 'PublishDialog'].forEach((name) => app.component(name, blank))
  app.component('StudioBar', bar)
  app.component('DialogBox', box)
  app.component('HelpDialog', help)
  app.component('TourStrip', strip)
  globalThis.boxes = []
  Object.assign(side, { Canvas: blank, Picker: blank, tabs: [{ key: 'edit', label: 'Edit', component: blank }], tab: 'edit', draft: { ...side.draft, done: [], undone: [] } })
  const root = nodeOf({})
  app.mount(root)
  await globalThis.began
  await settle()
  const all = (node) => [node, ...(node.children || []).flatMap(all)]
  return (fits) => all(root).find(fits)
}

test('a press on what is arranged opens the panel that is folded away on a narrow window', async (context) => {
  globalThis.matchMedia = () => ({ matches: true, addEventListener() {} })
  const side = sideOf({ picked: null })
  const find = await drawFrame(side)
  const isOpen = () => Boolean(find((node) => node.given?.class === 'st-panel-body'))
  assert.equal(isOpen(), false)
  context.mock.timers.enable({ apis: ['setTimeout'] })
  side.picked = { section: 's' }
  find((node) => node.tag === 'main').given.onClick({ target: { closest: () => null } })
  context.mock.timers.tick(500) // until no second press of a double click comes any more (folding.js)
  await nextTick()
  assert.equal(isOpen(), true)
})

test('the strip of the tour stands over the page, is told of a window over it, and is gone while the preview is shown', async () => {
  const side = sideOf({ help: HELP })
  const find = await drawFrame(side)
  const strip = () => find((node) => node.tag === 'tour-strip')?.given
  assert.deepEqual(strip(), { at: 0, covered: false })
  side.askPick()
  await nextTick()
  assert.equal(strip().covered, true)
  side.looking = true
  await nextTick()
  assert.equal(strip(), undefined)
})

test('the window for help opens when the bar asks for it, and the one to choose in is wide where the side wants it', async () => {
  const [plain, wide] = [sideOf(), sideOf({ widePicker: true })]
  await drawFrame(plain)
  globalThis.askFrame('help')
  await settle()
  assert.deepEqual(globalThis.boxes, [['Help']])
  plain.askPick()
  await settle()
  assert.deepEqual(globalThis.boxes.at(-1), ['What do you want to work on?', false])
  await drawFrame(wide)
  wide.askPick()
  await settle()
  assert.deepEqual(globalThis.boxes.at(-1), ['What do you want to work on?', true])
})

test('what a side says of what was published is told in its words, in the window where a link goes with them', async () => {
  const tells = async (published, isDone) => {
    const side = { draft: { publish: async () => isDone, drop: async () => {} }, ...(published ? { published: async () => published } : {}) }
    globalThis.openSide = () => side
    const events = []
    const dialog = (await load('PublishDialog.vue')).setup({}, { emit: (what) => events.push(what) })
    await globalThis.began
    const { said } = globalThis
    const before = said.length
    await dialog.publish()
    return [said.slice(before), events]
  }
  const link = { href: '/site/bikes' }
  assert.deepEqual(await tells({ said: 'Everybody sees it.', link }), [[], []], 'the window says it itself, and stays open for the link')
  assert.deepEqual(await tells('Seen from Monday on.'), [['Seen from Monday on.'], ['close']])
  assert.deepEqual(await tells(null), [['Published. Everybody sees it now.'], ['close']])
  assert.deepEqual(await tells({ said: 'Everybody sees it.', link }, false), [[], []], 'it was refused')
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
    '@client/search/conditions.js': moduleOf('export const [domainOf, groupIsWhole, newGroup, newRule, rulesFrom, searchableFields, wordsOf] = [null, () => false, () => ({ rules: [] }), (one) => one, null, (all) => all, null]'),
    '@client/server/api.js': moduleOf('export const api = {}'),
    '@client/shared/DialogBox.vue': nothing,
    '@client/shared/domain.js': moduleOf('export const dated = (domain) => domain'),
    '@client/shared/exchange.js': moduleOf('export const fieldsOf = (model) => globalThis.fieldsOf(model)'),
    '@client/shared/focus.js': stubs['@client/shared/focus.js'],
    '@client/shared/store.js': store,
    '@client/shared/texts.js': texts,
  })
  globalThis.fieldsOf = () => Promise.reject(new Error('no connection'))
  filter.setup({ model: 'res.partner' }, { emit() {}, expose() {} })
  await settle()
  assert.deepEqual(globalThis.said, ['no connection'])
  globalThis.fieldsOf = async (model) => [{ name: model }]
  const { fields, group } = filter.setup({ model: 'res.partner' }, { emit() {}, expose() {} })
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
  const { comesAfter } = await import('../../apps/studio/editor/src/screens/after.js')
  const { whereabouts } = await import('../../apps/studio/editor/src/screens/homes.js')
  const { side } = await import('../../apps/studio/editor/src/screens/side.js')
  const part = async (path) => (await import(new URL(`../../apps/studio/editor/src/${path}`, import.meta.url).href)).default
  const [Canvas, Add, Edit, Figure, History, Publish, Help, Tour, Filter] = await Promise.all(['screens/ScreenCanvas.vue', 'screens/AddToScreen.vue', 'screens/ScreenEdit.vue', 'screens/FigureEdit.vue', 'HistoryDialog.vue', 'PublishDialog.vue', 'HelpDialog.vue', 'TourStrip.vue', 'screens/NewFilter.vue'].map(part))
  // A side that shows this screen, as if it was opened.
  const showing = (kind, view) => {
    const screen = side()
    const shipped = parseXml(view)
    const fields = { name: { name: 'name', type: 'char', label: 'Name', searchable: true, sortable: true }, city: { name: 'city', type: 'char', label: 'City', searchable: true, sortable: true } }
    Object.assign(screen.draft, { thing: 1, content: [], published: { number: 0, content: [] }, ready: true })
    return Object.assign(screen, { kind, kinds: [], model: 'res.partner', fields, record: { id: 0, values: {} }, action: { id: 1 }, views: {}, shipped, arch: shipped, later: comesAfter(shipped, []), now: whereabouts(shipped, []), address: '1' })
  }
  const form = showing('form', '<form><sheet><group><field name="name"/></group></sheet></form>')
  assert.match(await pageWith(Canvas, form, useParts), /st-glass/u)
  assert.match(await pageWith(Add, form), /City/u)
  assert.match(await pageWith(Add, form), />Button</u)
  assert.match(await pageWith(Edit, form), /Nothing picked yet/u)
  form.pick(form.nodeOf({ tag: 'field', name: 'name', nth: 1 }))
  assert.match(await pageWith(Edit, form), /Who sees it/u)
  assert.match(await pageWith(History, form), /Nothing was published here yet/u)
  assert.match(await pageWith(Publish, form), /A note for the history/u)
  assert.doesNotMatch(await pageWith(Help, form), /Show me around/u)
  assert.doesNotMatch(await pageWith(Help, { help: { tour: { key: 'site', steps: [] } } }), /Show me around/u)
  assert.match(await pageWith(Help, { help: { tour: { key: 'site', steps: [{}] } } }), /Show me around/u)
  const [step] = HELP.tour.steps
  const strip = await pageWith(Tour, form, undefined, { tour: { at: 0, steps: HELP.tour.steps, step, isDone: false, isHeld: false } })
  assert.match(strip, /Step 1 of 2.*Look here\..*Next.*Leave it/su)
  assert.doesNotMatch(strip, /st-tour-ring/u, 'it is not known yet where the thing stands')
  const search = showing('search', '<search><field name="name"/></search>')
  assert.match(await pageWith(Canvas, search), /Typed words are looked for in.*Name/su)
  assert.match(await pageWith(Add, search), /New filter/u)
  globalThis.fetch = () => Promise.reject(new Error('gone'))
  assert.match(await pageWith(Filter, search, undefined, { model: search.model }), /What people see/u)
  await inTurn([['graph', '<graph><field name="city"/></graph>', /One bar for each/u], ['calendar', '<calendar date_start="city"/>', /Begins/u]], async ([kind, view, words]) => {
    assert.match(await pageWith(Figure, showing(kind, view)), words)
  })
})
