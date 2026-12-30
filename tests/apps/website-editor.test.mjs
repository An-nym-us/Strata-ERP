// Tests what is done to a page while an answer is on its way or another window is looked at: its settings (PageSettings.vue),
// a new page (PagePicker.vue), typing where the words stand and picking by finger and mouse (PageCanvas.vue). Run by itself:
// node --test tests/apps/website-editor.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'
import { beforeEach, test } from 'node:test'

import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { RUNNING_ADDRESSES } from '../../client/tests/running-addresses.js'
import { boxOfCells, cellAt } from '../../apps/website/editor/src/grid.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { settlePromises } from '../../client/tests/waiting.js'

const vue = new URL('../../client/node_modules/vue/index.mjs', import.meta.url).href
const { nextTick, shallowReactive, reactive } = await import(vue)
const source = (path) => readFileSync(new URL(path, import.meta.url), 'utf8')
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const clientsOwn = (name) => new URL(`../../client/src/shared/${name}`, import.meta.url).href
const kit = moduleOf(`${source('../../apps/studio/editor/src/kit/written.js')}
export { firstInTurn, inTurn, untilGiven } from '${clientsOwn('in-turn.js')}'
export { questions } from '${clientsOwn('newest.js')}'
export { submitForm } from '${clientsOwn('submit-form.js')}'
export const useSide = () => globalThis.side
export const [PanelPart, PanelPick, PanelSwitch, PanelText, StudioIcon] = [{}, {}, {}, {}, {}]
export const api = { model: (...asked) => globalThis.answer(...asked), call: (...asked) => globalThis.answer(...asked) }
export const attempt = async (work) => { try { return await work() } catch (problem) { globalThis.said.push(problem.message) } }
export const notify = (words) => globalThis.said.push(words)
export { glassPresses } from '${new URL('../../apps/studio/editor/src/kit/dragging.js', import.meta.url)}'
export const [sure, t, takeUp, toBox, fromBox] = [async () => true, (words) => words, (...given) => globalThis.taken.push(given), String, String]`)
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' ? { url: kit, shortCircuit: true } : next(name, context)) })
// setup() is run without a page around it: what waits for the page is done at once.
const mounted = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => { globalThis.began = work() }\nexport const onBeforeUnmount = () => {}`)
const nothing = moduleOf('export default {}')
const load = (name, stubs = {}) => loadComponent(new URL(`../../apps/website/editor/src/${name}`, import.meta.url), { vue: mounted, 'studio-kit': kit, ...stubs })
beforeEach(() => {
  globalThis.said = []
  globalThis.taken = []
  globalThis.CSS = { escape: String }
  globalThis.ResizeObserver = function ResizeObserver() {
    return { observe() {} }
  }
})

async function settingsOf(name) {
  const page = reactive({ id: 7, name: 'Bikes', path: 'bikes', publish_at: null })
  const side = reactive({ page, typed: {}, readPage: async () => {} })
  let open = null
  const held = new Promise((done) => {
    open = done
  })
  globalThis.answer = async (...asked) => {
    if (asked.includes('write') || asked.includes('make_front_page')) {
      await held
    }
    return { records: [{ description: '', picture: '', is_unlisted: false }] }
  }
  globalThis.side = side
  const settings = (await load(name, { './PictureChoice.vue': nothing, './TranslatePage.vue': nothing, './page-check.js': moduleOf('export const checkPage = () => []') })).setup({})
  return { side, settings, open }
}

test('what is typed in a box while it is being kept stays in it', async () => {
  await inTurn(['', ' and more'], async (more) => {
    const { side, settings, open } = await settingsOf('PageSettings.vue')
    settings.name.value = 'Our bikes '
    const kept = settings.keep({ name: 'Our bikes' })
    side.typed.name += more
    side.typed.path = 'typed beside it'
    open()
    await kept
    assert.deepEqual(side.typed, { path: 'typed beside it', ...(more ? { name: 'Our bikes  and more' } : {}) })
  })
})

test('an address typed while the page becomes the front page stays in its box', async () => {
  await inTurn(['', 'er'], async (more) => {
    const { side, settings, open } = await settingsOf('PageSettings.vue')
    settings.path.value = 'old'
    const kept = settings.putInFront()
    side.typed.path += more
    open()
    await kept
    assert.deepEqual(side.typed, more ? { path: 'older' } : {})
  })
})

test('a new page is not given an address of another language, before any page is open', async () => {
  const picker = await load('PagePicker.vue', { './ready.js': moduleOf('export const TEMPLATES = [{ label: "Empty", make: () => ({}) }]') })
  const side = { pages: [{ path: 'about' }], readPages: async () => {}, draft: { ready: false }, languages: () => assert.fail('no page is open') }
  const made = []
  const website = { content: { languages: [{ code: 'en' }, { code: 'fr' }] } }
  globalThis.answer = async (model, method, given) => (method === 'create' ? made.push(given.values.path) && { id: 1 } : { records: [website] })
  const pickerIn = (open) => {
    globalThis.side = open
    return picker.setup({}, { emit() {} })
  }
  const { name, make } = pickerIn(side)
  await globalThis.began
  await settlePromises(40)
  await inTurn(['FR', 'Café', 'About', 'Assets', '日本'], (typed) => {
    name.value = typed
    return make()
  })
  assert.deepEqual(made, ['fr-2', 'cafe', 'about-2', 'assets-2', undefined])
  made.length = 0
  const drafting = pickerIn({ ...side, draft: { ready: true }, languages: () => [{ code: 'en' }, { code: 'de' }] })
  await globalThis.began
  await inTurn(['FR', 'DE', 'EN'], (typed) => {
    drafting.name.value = typed
    return drafting.make()
  })
  assert.deepEqual(made, ['fr-2', 'de-2', 'en'])
})

test('typing on the page ends with the preview, and closing the box writes over nothing', async () => {
  const canvas = await load('PageCanvas.vue', { './WordsOnPage.vue': nothing })
  const item = shallowReactive({ id: 'a', type: 'title', text: [{ t: 'old' }] })
  const side = reactive({ html: '', looking: false, language: '', pickedItem: () => item, setItem: (values) => Object.assign(item, values) })
  globalThis.side = side
  const { frame, seen, say, typed } = canvas.setup({})
  const words = { dataset: { words: 'text' }, style: {}, getBoundingClientRect: () => ({ left: 0, top: 0, right: 9, bottom: 9 }) }
  frame.value = { contentDocument: { querySelectorAll: () => [words], defaultView: { getComputedStyle: () => ({}) } } }
  side.typeIn()
  assert.deepEqual([seen.typing.key, words.style.visibility], ['text', 'hidden'])
  say([{ t: 'new' }])
  assert.deepEqual(item.text, [{ t: 'new' }])
  side.looking = true
  await nextTick()
  assert.deepEqual([seen.typing, words.style.visibility], [null, ''])
  side.looking = false
  side.typeIn()
  say([{ t: 'newer' }])
  side.setItem({ text: [{ t: 'from the panel' }] })
  typed([{ t: 'newer' }])
  assert.deepEqual([seen.typing, item.text], [null, [{ t: 'from the panel' }]])
})

// A press as the browser tells it. `isLoose`: on the frame of a piece that is picked and can be dragged.
const pressAt = (x, y, pointerType = 'mouse', isLoose = false) => ({ clientX: x, clientY: y, pointerType, target: { closest: (what) => (isLoose && what === '.loose' ? {} : null) } })

test('a finger scrolls the page and picks with a tap, and drags a piece that is picked; the mouse does both at once', async () => {
  globalThis.addEventListener = () => {}
  const canvas = await load('PageCanvas.vue', { './WordsOnPage.vue': nothing })
  const item = { id: 'a', type: 'line', col: 1, span: 4, row: 1, rows: 1 }
  const site = reactive({
    html: '',
    looking: false,
    language: '',
    picked: null,
    nameOf: () => 'Line',
    pickedItem: () => (site.picked?.item ? item : null),
    pick: (section, piece = '') => (site.picked = section ? { section, item: piece } : null),
    pickPart: (part, entry) => (site.picked = { part, entry }),
  })
  globalThis.side = site
  const { glass, seen, press, tap, canStretch } = canvas.setup({}, { expose() {} })
  glass.value = { getBoundingClientRect: () => ({ left: 0, top: 0 }), closest: () => null }
  const whole = { left: 0, top: 0, right: 1200, bottom: 100 }
  const section = { id: 's', box: whole, grid: { ...whole, fromRight: false }, tracks: [40, 40], gap: 0, usual: 40, columns: 12, items: [{ id: 'a', box: { left: 0, top: 0, right: 400, bottom: 40 } }] }
  Object.assign(seen, { sections: [section], parts: [{ part: 'footer', entry: '', box: { left: 0, top: 200, right: 1200, bottom: 300 } }] })
  const isPicked = (wanted, count) => assert.deepEqual([site.picked && { ...site.picked }, globalThis.taken.length], [wanted, count])
  const finger = pressAt(150, 5, 'touch')
  press(finger)
  isPicked(null, 0)
  tap(finger)
  isPicked({ section: 's', item: 'a' }, 0)
  assert.equal(canStretch.value, true)
  press(pressAt(150, 5, 'touch', true))
  isPicked({ section: 's', item: 'a' }, 1)
  globalThis.taken[0][1].move(pressAt(350, 5))
  assert.equal(seen.landing.item.col, 3, 'it is held where the finger took it')
  press(pressAt(900, 5))
  isPicked({ section: 's', item: '' }, 1)
  press(pressAt(5, 5, 'pen'))
  isPicked({ section: 's', item: 'a' }, 2)
  press(pressAt(5, 250))
  isPicked({ part: 'footer', entry: '' }, 2)
  press(pressAt(5, 150))
  isPicked(null, 2)
  for (const still of [{ looking: true }, { looking: false, language: 'de' }]) {
    Object.assign(site, still)
    for (const event of [pressAt(5, 5), finger]) {
      press(event)
      tap(event)
    }
    isPicked(null, 2)
  }
})

test('the grid begins where the page is read from, and a piece lands where it is let go', () => {
  const grid = { left: 100, right: 1300, top: 0, bottom: 500 }
  for (const [fromRight, x, col] of [[false, 101, 1], [false, 1299, 12], [true, 101, 12], [true, 1299, 1]]) {
    const { col: found } = cellAt({ ...grid, fromRight }, [], 0, 40, { x, y: 5 })
    assert.equal(found, col)
    const box = boxOfCells({ ...grid, fromRight }, [], 0, 40, { col: found, span: 1, row: 1, rows: 1 })
    assert.ok(box.left <= x && x <= box.right, `${x} is in ${box.left} to ${box.right}`)
  }
  assert.deepEqual(boxOfCells({ ...grid, fromRight: true }, [], 0, 40, { col: 1, span: 4, row: 1, rows: 1 }), { left: 900, right: 1300, top: 0, bottom: 40 })
})

test('undo of a page stays after a refusal, and is gone once it is published', async () => {
  const draftOf = (name) => {
    const draft = reactive({ name, content: 0, done: [], undone: [], changed: true, overtaken: false, elsewhere: false, waiting: false, ready: true, history: [] })
    draft.change = (content) => {
      draft.done.push(draft.content)
      draft.content = content
    }
    draft.undo = () => draft.undone.push(draft.content) && (draft.content = draft.done.pop())
    draft.isTaken = true
    draft.publish = async () => {
      if (draft.isTaken) {
        Object.assign(draft, { done: [], undone: [] })
      }
      return draft.isTaken
    }
    draft.drop = draft.publish
    return draft
  }
  const code = source('../../apps/website/editor/src/drafts.js').replace("'vue'", `'${vue}'`).replace("'studio-kit'", `'${kit}'`)
  const { pairDrafts } = await import(moduleOf(code))
  await inTurn(['publish', 'drop'], async (way) => {
    const [page, shared] = [draftOf('page'), draftOf('shared')]
    const pair = pairDrafts(page, shared)
    pair.change({ page: 1 })
    pair.change({ page: 2, shared: 1 })
    pair.change({ shared: 2 })
    page.isTaken = false
    assert.equal(await pair[way](''), false)
    assert.equal(pair.done.length, 3)
    page.isTaken = true
    shared.isTaken = false
    assert.equal(await pair[way](''), false)
    assert.deepEqual(pair.done.map((drafts) => drafts.map(({ name }) => name)), [['shared'], ['shared']], 'the page is through, the rest is not')
    pair.undo()
    assert.equal(shared.content, 1)
    shared.isTaken = true
    assert.equal(await pair[way](''), true)
    assert.deepEqual([pair.done, pair.undone], [[], []])
  })
})

test('a link the editor takes is one the server takes: a host may begin with any letter that is not English', async () => {
  const { LINK } = await import('../../apps/website/editor/src/runs.js')
  // IsSafeLink in Content.cpp looks at the bytes: behind the scheme a letter, a digit, "+", "[" or any sign beyond English.
  for (const link of ['https://example.com', 'https://\u00fcber.example', 'https://\uffee.example', 'https://\u{10000}.example', 'https://\u{1f600}.example', 'https://\u{20000}.cn', 'https://\u{10ffff}', 'https://a.example/\u{1f600}', 'mailto:\u{1f600}@a.example', 'tel:+1', 'http://[::1]/', '/site/\u{1f600}', '#a-1']) {
    assert.equal(LINK.test(link), true, link)
  }
  for (const link of ['https://', 'https://.example', 'https:///a', 'https://\u007f', 'https:// a', 'https://\u{1f600} a', 'https://\u{1f600}<', 'https://a\u0001', '/a\u007f', '//a.example', 'http\u017f://a.example', '#\u{1f600}', ...RUNNING_ADDRESSES]) {
    assert.equal(LINK.test(link), false, link)
  }
})
