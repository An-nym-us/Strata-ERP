// Tests the website's side of the Studio (apps/website/editor/src/side.js) and the parts of its panel with the Studio's real kit
// against a pretended server whose answers wait until they are let through: what comes late must not be shown on another page, in
// another line, or in the place of what is newer. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-side.test.mjs
import assert from 'node:assert/strict'
import { registerHooks } from 'node:module'
import { beforeEach, test } from 'node:test'
import { effectScope, nextTick, reactive } from 'vue'

import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { inTurn } from '../../client/src/shared/in-turn.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.Node = { ELEMENT_NODE: 1, TEXT_NODE: 3 }
globalThis.document = { documentElement: { dataset: {}, lang: 'en' } }
const editor = (name) => new URL(`../../apps/website/editor/src/${name}`, import.meta.url)
const kitFile = new URL('../../apps/studio/editor/src/kit.js', import.meta.url).href
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' ? next(kitFile, context) : next(name, context)) })
const { side } = await import(editor('side.js').href)
const { newPiece, PIECES } = await import(editor('blocks.js').href)
const { pageWith } = await import('./drawn-part.mjs')
const { pairDrafts } = await import(editor('drafts.js').href)
const { LOOKS } = await import(editor('looks.js').href)
const { placed } = await import(editor('grid.js').href)
const { state } = await import('@client/shared/store.js')

// The Studio's kit for a part whose setup() is run alone: the side it asks for is globalThis.side.
const kitAlone = moduleOf(`export * from '${kitFile}'\nexport const useSide = () => globalThis.side`)
const load = (name, stubs = {}) => loadComponent(editor(name), { 'studio-kit': kitAlone, ...stubs })
const nothing = moduleOf('export default {}')
const settle = () => new Promise((done) => {
  setTimeout(done, 5)
})
const gate = () => {
  const made = {}
  made.passed = new Promise((open) => {
    made.open = open
  })
  return made
}

const THEME = LOOKS[0].theme
const pageOf = (id) => ({ id, name: `Page ${id}`, path: `p${id}`, is_published: true, publish_at: null })
const sectionOn = (id) => ({ sections: [{ id: `s${id}`, items: [] }] })
let world = null
// What the server answers, by the end of the address. `held`: what an answer waits for, decided when it is asked for.
const answers = {
  'website.page/search': () => ({ records: world.pages.map((page) => ({ ...page })) }),
  'website/search': () => ({ records: [{ id: 1, name: 'Site' }] }),
  'website.section/search': () => ({ records: [...world.kept] }),
  'website.picture/search': () => ({ records: [...world.pictures] }),
  'website/kit': () => ({ icons: [], pictures: [], fonts: [] }),
  'website/draw': ({ page, content }) => ({ html: `page ${page}: ${content.sections.map((section) => section.name || section.id).join()}`, words: { page: [`words of ${page}`], shared: [] } }),
  'work_on': ({ args: [thing] }, path) => ({ result: JSON.stringify({ published: 1, content: path.includes('page.version') ? sectionOn(thing) : { theme: THEME, footer: [], header: {}, menu: [], notice: {} }, draft: null, history: [] }) }),
  'keep_draft': () => ({ result: 'mark' }),
}
beforeEach(() => {
  world = { pages: [pageOf(1), pageOf(2)], kept: [], pictures: [], held: () => null, asked: [], isGone: false }
  state.message = null
  globalThis.fetch = async (path, { body } = {}) => {
    if (world.isGone) {
      throw new Error('no connection')
    }
    const given = body ? JSON.parse(body) : {}
    const name = Object.keys(answers).find((end) => path.endsWith(end))
    world.asked.push(name)
    const said = answers[name](given, path)
    await world.held(name, given)
    return { ok: true, status: 200, json: async () => said }
  }
})
// Holds back the next answer to `name` (`fits` this body), and gives the gate that lets it through.
const holdNext = (name, fits = () => true) => {
  const gateway = gate()
  let isUsed = false
  const before = world.held
  world.held = (asked, given) => {
    if (asked === name && !isUsed && fits(given)) {
      isUsed = true
      return gateway.passed
    }
    return before(asked, given)
  }
  return gateway
}
const opened = async (id = 1) => {
  const site = side()
  await site.open(String(id))
  return site
}

test('a page is opened with its name, its words and its drawing', async () => {
  const site = await opened()
  assert.deepEqual([site.address, site.title, site.html, site.words.page, site.page.id], ['1', 'Page 1', 'page 1: s1', ['words of 1'], 1])
  await assert.rejects(site.open('9'), /not there any more/u)
  assert.equal(site.address, '')
})

test('a drawing of the page that was left is not shown on the one that was opened after it', async () => {
  const site = await opened()
  const late = holdNext('website/draw')
  site.setSections([{ id: 's1', name: 'changed', items: [] }])
  await settle()
  await site.open('2')
  const shown = []
  assert.equal(site.html, 'page 2: s2')
  const again = holdNext('website/draw') // the page is drawn once more after the late answer: what stands there until then
  late.open()
  await settle()
  shown.push(site.html, ...site.words.page)
  again.open()
  await settle()
  assert.deepEqual([shown, site.html], [['page 2: s2', 'words of 2'], 'page 2: s2'])
})

test('the page is drawn one time after the other, and the newest content is drawn last', async () => {
  const site = await opened()
  const first = holdNext('website/draw')
  const before = world.asked.filter((name) => name === 'website/draw').length
  const name = async (words) => {
    site.setSections([{ id: 's1', name: words, items: [] }])
    await settle()
  }
  await name('one')
  await name('two')
  await name('three')
  first.open()
  await settle()
  assert.deepEqual([site.html, world.asked.filter((asked) => asked === 'website/draw').length - before], ['page 1: three', 2])
})

test('what is read of a page after it was left does not take the place of the page that is open', async () => {
  const site = await opened()
  const late = holdNext('website.page/search')
  const read = site.readPage(1)
  await site.open('2')
  late.open()
  assert.equal((await read).id, 1, 'whoever asked gets it')
  assert.deepEqual([site.page.id, site.title], [2, 'Page 2'])
})

test('of two answers about one page, or one list, the one that was asked for last is shown', async () => {
  const site = await opened()
  const late = holdNext('website.page/search')
  const old = site.readPage(1)
  await settle()
  world.pages = [{ ...pageOf(1), name: 'Renamed' }]
  await site.readPage(1)
  late.open()
  await old
  assert.deepEqual([site.title, site.pages.map((page) => page.name)], ['Renamed', ['Renamed']])
  world.kept = [{ id: 5, name: 'Deleted since' }]
  const lateKept = holdNext('website.section/search')
  const kept = site.readKept()
  await settle()
  world.kept = []
  await site.readKept()
  lateKept.open()
  await kept
  assert.deepEqual(site.kept, [])
})

test('what was published is said of the page it was, also when it cannot be read again', async () => {
  const site = await opened()
  world.isGone = true
  assert.match(await site.published(), /Everybody sees it now/u)
  world.isGone = false
  world.pages = [{ ...pageOf(1), publish_at: '2027-01-01 08:00:00' }, pageOf(2)]
  const late = holdNext('website.page/search')
  const said = site.published()
  await site.open('2')
  late.open()
  assert.match(await said, /Visitors see it from/u)
})

test('a picture added while the list of them is on its way stays in it, and the list is asked for once', async () => {
  const site = await opened()
  world.pictures = [{ id: 1, name: 'old' }]
  const late = holdNext('website.picture/search')
  const both = [site.readOwn(), site.readOwn()]
  await settle()
  site.own = [{ id: 2, name: 'new' }, ...site.own]
  late.open()
  await Promise.all(both)
  assert.deepEqual([site.own.map((picture) => picture.name), world.asked.filter((name) => name === 'website.picture/search').length], [['new', 'old'], 1])
  await site.readOwn()
  assert.deepEqual(site.own.map((picture) => picture.id), [2, 1])
})

// ---- the two drafts of a page ----

const draftOf = (more) => reactive({ content: 0, done: [], undone: [], changed: true, elsewhere: false, keep: async () => true, ...more })

test('whoever leaves while a page is being published waits until what every page shares is published too', async () => {
  const held = gate()
  const seen = []
  const page = draftOf({ publish: async () => seen.push('page') })
  const shared = draftOf({ publish: () => held.passed.then(() => seen.push('shared')) })
  const pair = pairDrafts(page, shared)
  const done = pair.publish('')
  const left = pair.keep().then(() => seen.push('left'))
  await settle()
  assert.deepEqual(seen, ['page'])
  held.open()
  await Promise.all([done, left])
  assert.deepEqual(seen, ['page', 'shared', 'left'])
})

test('whoever leaves waits also for what is published while the draft is being kept', async () => {
  const [keeping, publishing] = [gate(), gate()]
  const seen = []
  const page = draftOf({ keep: () => keeping.passed, publish: () => publishing.passed.then(() => seen.push('page')) })
  const pair = pairDrafts(page, draftOf({ publish: async () => seen.push('shared') }))
  const left = pair.keep().then((isKept) => seen.push(isKept))
  await settle()
  const done = pair.publish('')
  keeping.open(true)
  await settle()
  assert.deepEqual(seen, [])
  publishing.open()
  await Promise.all([done, left])
  assert.deepEqual(seen, ['page', 'shared', true])
})

test('an earlier version that was not brought back is no step to undo', async () => {
  const answered = [false, undefined]
  const page = draftOf({ bringBack: async () => answered.shift() })
  const pair = pairDrafts(page, draftOf())
  const [{ bringBack }] = pair.histories
  assert.equal(await bringBack(1), false)
  assert.equal(pair.done.length, 0)
  assert.equal(await bringBack(1), true)
  assert.equal(pair.done.length, 1)
})

// ---- the panel ----

test('what was read of a page before it was changed does not take the place of what was read after', async () => {
  const about = { 1: { description: 'before', picture: '', is_unlisted: false } }
  answers['website.page/read'] = ({ ids: [id] }) => ({ records: [{ ...about[id] }] })
  answers['website.page/write'] = ({ ids: [id], values }) => Object.assign(about[id], values)
  answers['website.forward/search'] = () => ({ records: [] })
  const read = []
  const site = reactive({ page: pageOf(1), typed: {}, readPage: async (id) => read.push(id), draft: {}, pages: [] })
  globalThis.side = site
  const late = holdNext('website.page/read')
  const settings = (await load('PageSettings.vue', { './PictureChoice.vue': nothing, './TranslatePage.vue': nothing })).setup({}, {})
  await settle()
  settings.description.value = 'after'
  await settings.keep({ description: 'after' })
  late.open()
  await settle()
  assert.deepEqual([settings.description.value, site.typed], ['after', {}])
  // Another page is opened while it is kept: that one's boxes are left alone, and it is the first page that is read again.
  const writing = holdNext('website.page/write')
  settings.description.value = 'third'
  const kept = settings.keep({ description: 'third' })
  Object.assign(site, { page: pageOf(2), typed: { description: 'third' } })
  writing.open()
  await kept
  assert.deepEqual([site.typed, read], [{ description: 'third' }, [1, 1]])
})

test('a new page asked for twice at once is made once', async () => {
  const made = []
  answers['website.page/create'] = ({ values }) => ({ id: made.push(values.path) })
  globalThis.side = { pages: [], readPages: async () => {}, draft: { ready: false } }
  const picker = (await load('PagePicker.vue', { vue: moduleOf(`export * from '${import.meta.resolve('vue')}'\nexport const onMounted = () => {}`) })).setup({}, { emit() {} })
  picker.name.value = 'Our bikes'
  await Promise.all([picker.make(), picker.make()])
  assert.deepEqual([made, picker.making.busy], [['our-bikes'], false])
})

test('a line keeps its name wherever it is moved, so that what comes late finds it, and one that is gone is never found', async () => {
  const props = reactive({ field: { key: 'list', line: [{}, {}], fresh: () => ({ title: 'new' }) }, modelValue: [{ title: 'a' }, { title: 'b' }, { title: 'c' }] })
  const list = await load('LineList.vue')
  const scope = effectScope()
  const lines = scope.run(() => list.setup(props, { emit: (_, { lines: next }) => (props.modelValue = JSON.parse(JSON.stringify(next))) }))
  const namesOf = async (work) => {
    work()
    await nextTick()
    return Object.fromEntries(props.modelValue.map((line, at) => [line.title, lines.names.value[at]]))
  }
  const first = await namesOf(() => {})
  assert.equal(new Set(Object.values(first)).size, 3)
  assert.deepEqual(await namesOf(() => lines.move(0, 1)), { b: first.b, a: first.a, c: first.c })
  assert.deepEqual(props.modelValue.map((line) => line.title), ['b', 'a', 'c'])
  assert.deepEqual(await namesOf(() => lines.move(2, -1)), { b: first.b, c: first.c, a: first.a })
  assert.deepEqual(await namesOf(() => lines.remove(0)), { c: first.c, a: first.a })
  assert.deepEqual(await namesOf(() => lines.set(1, { title: 'A' })), { c: first.c, A: first.a })
  const more = await namesOf(() => lines.add())
  assert.deepEqual([more.c, more.A, more.new], [first.c, first.a, lines.added.value])
  // Something else on the page was changed: the same lines come as new objects.
  assert.deepEqual(await namesOf(() => (props.modelValue = props.modelValue.map((line) => ({ ...line })))), more)
  // Undo, step by step: what stands there again is known by what it says, and one that was only written over by its place.
  assert.deepEqual(await namesOf(() => (props.modelValue = [{ title: 'c' }, { title: 'A' }])), { c: first.c, A: first.a })
  assert.deepEqual(await namesOf(() => (props.modelValue = [{ title: 'c' }, { title: 'a' }])), { c: first.c, a: first.a })
  const back = await namesOf(() => (props.modelValue = [{ title: 'b' }, { title: 'c' }, { title: 'a' }]))
  assert.deepEqual([back.c, back.a, Object.values({ ...first, ...more }).includes(back.b)], [first.c, first.a, false])
  assert.deepEqual(await namesOf(() => (props.modelValue = [{ title: 'b' }, { title: 'a' }, { title: 'c' }])), back)
  // Done here, undone and done again: the third time the lines are those of the first, but not in the order they stand in.
  const lineNames = async (work) => Object.entries(await namesOf(work)).sort()
  const moved = await lineNames(() => lines.move(0, 1))
  assert.deepEqual(moved, Object.entries(back).sort())
  const [undone, again] = [[{ title: 'b' }, { title: 'a' }, { title: 'c' }], [{ title: 'a' }, { title: 'b' }, { title: 'c' }]]
  assert.deepEqual(await lineNames(() => (props.modelValue = undone)), moved)
  assert.deepEqual(await lineNames(() => (props.modelValue = again)), moved)
  // Two that say the same keep a name each.
  await namesOf(() => (props.modelValue = [{ title: 'c' }, { title: 'c' }, { title: 'x' }]))
  assert.equal(new Set(lines.names.value).size, 3)
  assert.equal(lines.names.value[0], back.c)
  scope.stop()
})

test('a piece in the way moves down until it stands on nothing', () => {
  const at = (id, row, rows = 2) => ({ id, col: 1, span: 12, row, rows })
  assert.deepEqual(placed([at('a', 1), at('b', 3), at('c', 5)], at('new', 1, 3)).map(({ id, row }) => [id, row]), [['a', 4], ['b', 6], ['c', 8], ['new', 1]])
  assert.equal(placed([at('a', 1, 30), at('b', 31, 30)], at('new', 1)), null)
})

test('every part of the panel is drawn with the side the frame gave once, whatever is picked', async () => {
  const site = await opened()
  const items = Object.keys(PIECES).map((type, at) => ({ ...newPiece(type, 1, 1 + at), id: `i${at}` }))
  site.setSections([{ id: 's1', background: 'art:hills', items }])
  site.setShared({ menu: [{ id: 'm1', title: 'More', to: '', list: [{ title: 'Below', to: '' }] }] })
  world.pictures = [{ id: 1, name: 'mine', key: 'k', picture: { id: 3, name: 'mine.png', kind: 'image/png', size: 1, small: false } }]
  await settle()
  const drawnAs = (key) => pageWith(site.tabs.find((one) => one.key === key).component, site)
  assert.match(await drawnAs('add'), /Drag a piece to its place/u)
  assert.match(await drawnAs('look'), /Ready looks/u)
  assert.match(await drawnAs('page'), /What the page is called/u)
  assert.match(await drawnAs('edit'), /Nothing picked yet/u)
  site.pickPart('header', 'm1')
  assert.match(await drawnAs('edit'), /Header and menu.*Opens to more/su)
  site.pickPart('footer')
  assert.match(await drawnAs('edit'), /Last line/u)
  site.pick('s1')
  assert.match(await drawnAs('edit'), /Words on the picture/u)
  // One after the other: a part is drawn with what is picked then.
  await inTurn(items, async ({ id, type }) => {
    site.pick('s1', id)
    const said = await drawnAs('edit')
    assert.ok(said.includes(PIECES[type].label), type)
  })
  assert.match(await pageWith(site.Picker, site), /Page 2.*Or make a new page/su)
  assert.match(await pageWith(site.Canvas, site), /iframe.*st-glass/su)
})
