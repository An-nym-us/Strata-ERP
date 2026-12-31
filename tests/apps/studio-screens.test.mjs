// Tests of the screens people arrange in Studio, drawn with the client's own parts: that what is under the pointer is what is picked,
// moved and hidden, whatever of a list is not drawn, and what the panel says of a thing. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-screens.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, test } from 'node:test'
import { h, markRaw, nextTick } from 'vue'
import { createMemoryHistory, createRouter, matchedRouteKey } from 'vue-router'

import { loadComponent, loadModule, moduleOf } from '../../client/tests/component.js'
import { createApp, templateOf, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { inTurn } from '../../client/src/shared/in-turn.js'

const kept = new Map() // what the browser remembers
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: (key) => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value) } })
globalThis.Node = {} // what the tests draw with (drawing.js) has no kinds of nodes
globalThis.document = { documentElement: { dataset: {} }, activeElement: null }
globalThis.fetch = () => Promise.reject(new Error('no server'))
globalThis.window = { location: { hash: '' }, addEventListener() {}, removeEventListener() {} }
globalThis.addEventListener = () => {}
globalThis.MutationObserver = function MutationObserver() {
  return { observe() {}, disconnect() {} }
}

const { pageWith } = await import('./drawn-part.mjs')
const EDITOR = new URL('../../apps/studio/editor/src/', import.meta.url)
const editorPart = (name) => import(new URL(name, EDITOR).href)
const { EditableList } = await editorPart('screens/EditableNode.js')
const { side } = await editorPart('screens/side.js')
const { comesAfter } = await editorPart('screens/after.js')
const { whereabouts } = await editorPart('screens/homes.js')
const { parseXml } = await import('@client/views/xml.js')
const { useParts } = await import('@client/parts.js')
const { forgetFields } = await import('@client/shared/exchange.js')
const { api, session } = await import('@client/server/api.js')
const { state } = await import('@client/shared/store.js')

const field = (name, label, type = 'char', more = {}) => [name, { name, label, type, searchable: true, sortable: true, ...more }]
const ORDER = Object.fromEntries([
  field('name', 'Number'), field('warehouse_id', 'Warehouse', 'many2one', { model: 'stock.warehouse' }), field('delivery', 'Delivery Status', 'selection', { selection: [] }),
  field('total', 'Total', 'float'), field('state', 'Status', 'selection', { selection: [{ value: 'draft', label: 'Quotation' }, { value: 'sale', label: 'Order' }] }), field('sequence', 'Sequence', 'integer'),
])
beforeEach(() => {
  kept.clear()
  forgetFields()
  session.user = { uid: 2, may_export: false }
  api.model = async (_model, action) => (action === 'fields_get' ? { fields: Object.values(ORDER) } : new Promise(() => {})) // no record comes
})

// A side that shows this screen, as if it was opened.
function showing(kind, view, more = {}) {
  const screen = side()
  const shipped = markRaw(parseXml(view))
  Object.assign(screen.draft, { thing: 1, content: [], published: { number: 0, content: [] }, ready: true })
  return Object.assign(screen, { kind, kinds: [], model: 'sale.order', fields: ORDER, record: { id: 0, values: {} }, action: { id: 1, res_model: 'sale.order', kinds: [kind], domain: [], context: {} }, views: { ids: { [kind]: 5 }, may: {}, fields: ORDER }, shipped, arch: shipped, later: markRaw(comesAfter(shipped, [])), now: markRaw(whereabouts(shipped, [])), address: '1', ...more })
}

// ---- the columns of a list ----

const WIDE = 100
const boxAt = (nth) => ({ left: nth * WIDE, top: 0, right: (nth + 1) * WIDE, bottom: 30, width: WIDE, height: 30 })
const allIn = (node) => [node, ...(node.children || []).flatMap(allIn)]
// The headings alone of the client's own list, without the card that a heading can open.
const heading = moduleOf(`import { h } from '${import.meta.resolve('vue')}'\nexport default { name: 'FieldCard', props: { tag: String, field: Object, attrs: Object, model: String }, render() { return h(this.tag, this.$slots.default()) } }`)
const { EditableList: drawnList } = await loadModule(new URL('screens/EditableNode.js', EDITOR), { '@client/debug/FieldCard.vue': heading })
const List = { ...drawnList, components: { FieldCard: drawnList.components.FieldCard } }
// The page of the client a list stands on.
const onPage = (app) => {
  app.use(createRouter({ history: createMemoryHistory(), routes: [{ path: '/:any(.*)*', component: { render: () => null } }] }))
  app.provide(matchedRouteKey, { value: { leaveGuards: new Set(), updateGuards: new Set() } })
}
// The list as the client draws it here, with a box for each of its headings beside the one before it. Gives the headings' words from
// left to right, and what the glass over them does.
async function listCanvas(screen) {
  const marks = new Map()
  const app = createApp({ render: () => h(List, { kind: 'list', action: screen.action, screens: { ...screen.views, list: screen.later.seen }, trail: { action: 1, record: '', links: [], from: null }, crumbs: [] }) })
  onPage(app)
  app.provide('drawn', marks)
  const said = watchDrawing(app)
  const page = {}
  app.mount(page)
  await nextTick()
  const heads = allIn(page).filter((node) => node.tag === 'th' && node.given?.class !== 'check')
  heads.forEach((head, nth) => (head.getBoundingClientRect = () => boxAt(nth)))
  assert.deepEqual(said(), [])
  const taken = []
  globalThis.takenUp = (...given) => taken.push(given)
  const quiet = "export const onMounted = () => {}\nexport const onBeforeUnmount = () => {}\nexport const getComputedStyle = null"
  const vue = moduleOf(`export * from '${import.meta.resolve('vue')}'\n${quiet}\nexport const provide = (name, value) => name === 'drawn' && (globalThis.drawn = value)`)
  const { usePointing } = await loadModule(new URL('screens/pointing.js', EDITOR), {
    vue, '../kit/dragging.js': moduleOf(`export { glassPresses } from '${new URL('kit/dragging.js', EDITOR)}'\nexport const takeUp = (...given) => globalThis.takenUp(...given)`),
  })
  globalThis.pointingAt = usePointing
  globalThis.side = screen
  const canvas = await loadComponent(new URL('screens/ScreenCanvas.vue', EDITOR), {
    vue, './pointing.js': moduleOf('export const usePointing = (...given) => globalThis.pointingAt(...given)'), '../kit/own-side.js': moduleOf('export const useSide = () => globalThis.side'),
  })
  const { VIEWS, paper, pointing } = canvas.setup({}, {})
  assert.equal(VIEWS.list, EditableList)
  marks.forEach((mark, key) => globalThis.drawn.set(key, mark))
  const table = { getBoundingClientRect: () => ({ left: 0, top: 0, right: heads.length * WIDE, bottom: 300 }) }
  paper.value = { getBoundingClientRect: () => ({ left: 0, top: 0 }), querySelector: (what) => (what === 'table.grid' ? table : null), closest: () => null }
  const press = (nth) => pointing.press({ clientX: (nth * WIDE) + 40, clientY: 200, pointerType: 'mouse', preventDefault() {}, target: { closest: () => null } })
  return { words: heads.map((head) => textOf(head).trim()), press, pointing, taken, close: () => app.unmount() }
}

// What is not drawn, each in a list of its own between others that are; `ticked`: what the person chose for this list.
const COLUMNS = '<field name="state"/>'
const LISTS = {
  'a column that is hidden at first': ['<field name="name"/><field name="warehouse_id" optional="hide"/><field name="total"/>', {}, ['Number', 'Total', 'Status']],
  'a column the person took off': ['<field name="name"/><field name="warehouse_id" optional="show"/><field name="total"/>', { warehouse_id: false }, ['Number', 'Total', 'Status']],
  'a column the person put on': ['<field name="name"/><field name="warehouse_id" optional="hide"/><field name="delivery" optional="hide"/><field name="total"/>', { delivery: true }, ['Number', 'Delivery Status', 'Total', 'Status']],
  'columns that are hidden': ['<field name="name" invisible="1"/><field name="warehouse_id" column_invisible="1"/><field name="total"/>', {}, ['Total', 'Status']],
  'the grip the rows are dragged by': ['<field name="sequence" widget="handle"/><field name="name"/>', {}, ['Number', 'Status']],
  'what is no field, and what the model has not': ['<button name="go" type="object" string="Go"/><field name="gone"/><field name="name"/><group name="g"><field name="total"/></group><button name="on" type="object" string="On"/>', {}, ['Number', 'Status']],
  'a field that is there twice': ['<field name="name"/><field name="total" optional="hide"/><field name="total" string="Total again"/>', { }, ['Number', 'Total again', 'Status']],
}

for (const [what, [columns, ticked, words]] of Object.entries(LISTS)) {
  test(`in a list the column under the pointer is the one that is picked and dragged: ${what}`, async () => {
    kept.set('strata.columns', JSON.stringify({ 'sale.order/5': ticked }))
    const screen = showing('list', `<list>${columns}${COLUMNS}</list>`)
    const list = await listCanvas(screen)
    assert.deepEqual(list.words, words)
    words.forEach((word, nth) => {
      list.press(nth)
      assert.equal(screen.nameNow(screen.picked), word)
      assert.equal(list.taken.at(-1)[1].name, word, 'and it is that one that is dragged')
      assert.deepEqual([list.pointing.pickedBox.left, list.pointing.pickedBox.bottom], [nth * WIDE, 300], 'with the ring round it')
    })
    list.close()
  })
}

test('a column is put beside the one it is let go at, whatever is not drawn between them', async () => {
  const screen = showing('list', `<list><field name="name"/><field name="warehouse_id" optional="hide"/><field name="total"/>${COLUMNS}</list>`)
  const list = await listCanvas(screen)
  const wanted = []
  screen.change = (wish) => wanted.push(wish([]))
  const putBack = globalThis.getComputedStyle
  globalThis.getComputedStyle = () => ({ direction: 'ltr' })
  list.press(2)
  const [, carried] = list.taken.at(-1)
  carried.move({ clientX: WIDE + 10, clientY: 100 })
  carried.drop()
  globalThis.getComputedStyle = putBack
  list.close()
  assert.deepEqual(wanted[0].map(({ what, where, at }) => [what.name, where, at.name]), [['state', 'before', 'total']])
})

test('groups stand beside each other and what is in one below, but on paper, where only the totals do', async () => {
  const { isRow } = await editorPart('screens/places.js')
  const flat = (view) => {
    const arch = parseXml(view)
    const [holder] = arch.children
    return isRow(arch, holder, holder.children[0])
  }
  const [facts, group, totals] = ['<group><field name="a"/></group>', '<group><group/></group>', '<group class="totals"><field name="a"/></group>']
  assert.deepEqual([facts, group].map((inside) => flat(`<form>${inside}</form>`)), [false, true])
  assert.deepEqual([facts, totals].map((inside) => flat(`<document>${inside}</document>`)), [true, false])
})

test('the headings are the ones people see, with their words and what the list says of them', async () => {
  const { default: canvas } = await editorPart('screens/ScreenCanvas.vue')
  const page = await pageWith(canvas, showing('list', '<list><field name="name"/><field name="total" optional="hide"/><field name="state"/></list>'), (app) => {
    useParts(app)
    onPage(app)
  })
  const heads = [...page.matchAll(/<th class="([^"]*)"[^>]*>([\s\S]*?)<\/th>/gu)].map(([, looks, inside]) => [looks, inside.replace(/<[^>]*>/gu, '').trim()])
  assert.deepEqual(heads.filter(([looks]) => looks !== 'check').map(([looks, words]) => [looks.includes('sortable'), words]), [[true, 'Number'], [true, 'Status']])
})

// ---- the screen that is shown ----

test('the keys do not reach what is only shown', async () => {
  const { default: canvas } = await editorPart('screens/ScreenCanvas.vue')
  const page = await pageWith(canvas, showing('form', '<form><header><button name="go" type="object" string="Confirm"/></header><sheet><field name="name"/></sheet></form>'), useParts)
  const [, before, inside] = /^([\s\S]*?)<div inert[^>]*>([\s\S]*)<div class="st-glass"/u.exec(page)
  assert.match(inside, /Confirm/u)
  assert.doesNotMatch(before, /Confirm/u)
})

test('a form that is previewed on a phone is drawn as the phone draws it, and nothing else is', async () => {
  const { default: canvas } = await editorPart('screens/ScreenCanvas.vue')
  const looks = []
  const putBack = [globalThis.document, globalThis.matchMedia]
  globalThis.document = { documentElement: { dataset: {}, classList: { toggle: (name, on) => looks.push([name, on]) } } }
  globalThis.matchMedia = () => ({ matches: true, addEventListener() {} })
  const [form, list] = [['form', '<form><field name="name"/></form>'], ['list', '<list><field name="name"/></list>']]
  await inTurn([[form, false], [list, true], [form, true]], ([shown, looking]) => pageWith(canvas, showing(...shown, { looking }), (app) => {
    useParts(app)
    onPage(app)
  }))
  ;[globalThis.document, globalThis.matchMedia] = putBack
  assert.deepEqual(looks, [['is-phone', true]])
})

test('a title stands apart from the number in it, and says beside it when it is printed', async () => {
  const { default: PaperCanvas } = await editorPart('screens/PaperCanvas.vue')
  const view = `<document string="Quotation"><title string="Quotation" domain="[('state', '=', 'draft')]"><field name="name"/></title><title string="Order" domain="[('state', '=', 'sale')]"><field name="name"/></title></document>`
  const screen = showing('document', view, { record: { id: 7, values: {} } })
  const ref = (value) => ({ __v_isRef: true, value })
  screen.documents.list = []
  screen.later = { ...screen.later, sheet: { company: ref({ name: 'Us' }), addressee: [], kept: new Map([["[('state', '=', 'draft')]", true], ["[('state', '=', 'sale')]", false]]), values: { name: 'S00007' }, names: {}, lines: {} } }
  const page = await pageWith(PaperCanvas, screen)
  const [quotation, order] = page.match(/<h1[\s\S]*?<\/h1>/gu)
  const words = (html) => html.replace(/<!--.*?-->/gu, '').replace(/<small[\s\S]*/u, '').replace(/<[^>]+>/gu, '')
  assert.deepEqual([words(quotation), words(order)], ['Quotation S00007', 'Order S00007'])
  assert.match(order, /<small class="st-why">Only when/u)
})

// ---- who sees it ----

test('the panel says which roles the app keeps a thing to, and what else decides whether it is there', async () => {
  const { default: ScreenEdit } = await editorPart('screens/ScreenEdit.vue')
  const screen = showing('form', `<form><sheet><group><field name="name"/><field name="total"/></group><group invisible="state == 'sale'"><field name="state"/></group><field name="delivery"/><field name="sequence"/></sheet></form>`)
  screen.roles = [{ key: 'sale.manager', name: 'Sales manager' }, { key: 'sale.seller', name: 'Seller' }]
  const whole = `<form><sheet><group groups="sale.manager,sale.seller"><field name="name"/><field name="total" and_groups="! sale.seller;gone.role"/></group><group invisible="state == 'sale'"><field name="state"/></group><field name="delivery" groups=""/><field name="sequence"/></sheet></form>`
  api.call = async (_model, _ids, method) => (method === 'written' ? JSON.stringify({ whole }) : '')
  const { seers } = await editorPart('screens/seen.js')
  const { learn, lines, isKept } = seers(screen)
  const [first, second, delivery, plain] = screen.arch.children[0].children
  const [name, total] = first.children
  assert.deepEqual([lines(name), isKept(name)], [[], false], 'nothing is said before it is known')
  await learn()
  const few = 'The app shows this only to people with the role Sales manager or Seller.'
  assert.deepEqual([lines(first), isKept(first)], [[few], true])
  assert.deepEqual([lines(name), isKept(name)], [[few], false], 'it stands in what is kept to them')
  assert.deepEqual(lines(total), ['The app does not show this to people with the role Seller.', 'The app shows this only to some people.', few])
  assert.deepEqual(lines(delivery), ['The app shows this to nobody.'])
  assert.deepEqual([lines(second), lines(second.children[0]), lines(plain)], [[], ['It is not always there: the app decides that for each record.'], []])
  screen.keptTo = new Map([[screen.shipped.children[0].children[0], ['sale.manager,sale.seller']]])
  screen.pick(first)
  assert.ok((await pageWith(ScreenEdit, screen)).includes(few))
})

test('what the app keeps to some roles has a lock on the glass, and not in the preview', async () => {
  const { default: PointingGlass } = await editorPart('screens/PointingGlass.vue')
  const pointing = { marks: [], locks: [], few: [{ left: 5 }, { left: 9 }], frame: ({ left }) => ({ left: `${left}px` }) }
  const screen = showing('form', '<form><field name="name"/></form>')
  const locksOf = async () => (await pageWith(PointingGlass, screen, undefined, { pointing })).match(/<div class="st-few"[^>]*><svg/gu) || []
  const locks = await locksOf()
  assert.deepEqual(locks.map((one) => /left:\s*(\d+)px/u.exec(one)[1]), ['5', '9'])
  screen.looking = true
  assert.deepEqual(await locksOf(), [])
})

test('where the server cannot say who sees what, nothing is said of it', async () => {
  const { seers } = await editorPart('screens/seen.js')
  const screen = showing('list', '<list><field name="name" optional="hide"/><field name="total" optional="show"/><field name="state" column_invisible="1"/></list>')
  api.call = async () => Promise.reject(new Error('gone'))
  const { learn, lines } = seers(screen)
  await learn()
  assert.deepEqual(screen.arch.children.map(lines), [['This column is hidden at first. Each person can show it in their own list.'], ['Each person can hide this column in their own list.'], []])
})

test('who needs a thing has the picture of the app, and where it is no app a sign of Studio', async () => {
  const [{ default: NeedLines }, { ICONS }] = await Promise.all(['kit/NeedLines.vue', 'kit/icons.js'].map(editorPart))
  const lines = [{ key: 'a', app: 'sale', words: 'Sales asks for it.' }, { key: 'b', app: '', icon: 'number', words: 'The total goes with it.' }]
  const [app, total] = (await pageWith(NeedLines, {}, useParts, { lines })).match(/<li[\s\S]*?<\/li>/gu)
  assert.doesNotMatch(app, /st-sign/u)
  assert.ok(total.includes('class="st-sign"') && total.includes(ICONS.number), total)
  const css = readFileSync(new URL('studio.css', EDITOR), 'utf8').split('\n')
  const ink = (selector) => css.find((rule) => rule.startsWith(`${selector} {`))?.match(/[{ ]color: ([^;]+);/u)?.[1]
  assert.deepEqual([ink('.st-needs li > .st-sign:first-child'), ink('.st-needs li > :first-child, .st-comes-after > span[aria-hidden]')], ['var(--ink-soft)', '#fff'], 'white is for the pictures of apps')
})

test('who will not find an entry is said over the screens to choose from, and beside its roles', async () => {
  const [{ default: EntryWork }, { default: EntryEdit }] = await Promise.all(['apps/EntryWork.vue', 'apps/EntryEdit.vue'].map(editorPart))
  const offers = [{ action: 'sale.action', name: 'Sales / Orders', label: 'Orders', model: 'sale.order', rules: true }]
  const window = await pageWith(EntryWork, { offers })
  const [said, listed] = ['Everybody sees only what they may see.', 'Sales / Orders'].map((words) => window.indexOf(words))
  assert.ok(said > 0 && said < listed, 'below a long list nobody would see it')
  const opens = { kind: 'records', action: 'sale.action', conditions: [['total', '>', 5]] }
  const app = { offers, picked: 'studio_a', roles: [], line: { key: 'studio_a', label: 'Big ones', entry: { name: 'studio_a', label: 'Big ones', opens } }, stepOf: () => null, called: () => 'Orders', deed: () => 'It opens Orders', say() {} }
  assert.match(await pageWith(EntryEdit, app), /Everybody who may see what it opens and what its rules ask about/u)
})

// ---- fields and rules ----

test('a field has the sign of what it holds, and a new rule asks about one that people know', async () => {
  const { askedFirst, pictureFor } = await editorPart('screens/fields.js')
  const { PICTURES } = await editorPart('kit/icons.js').then((all) => ({ PICTURES: Object.values(all).find((one) => one?.text && one?.coin) }))
  const signs = ['char', 'text', 'integer', 'monetary', 'boolean', 'date', 'selection', 'many2one', 'many2many', 'one2many', 'binary', 'other'].map((type) => pictureFor({ type }))
  assert.deepEqual(signs, ['text', 'words', 'number', 'coin', 'tick', 'clock', 'choice', 'link', 'tag', 'bars', 'form', 'text'])
  assert.ok(signs.every((sign) => sign in PICTURES))
  assert.equal(pictureFor(), 'text')
  const first = (...names) => askedFirst(names.map((name) => ({ name, type: name.startsWith('is') ? 'boolean' : 'char' }))).name
  assert.deepEqual([first('activity_ids', 'email', 'name'), first('activity_ids', 'is_open', 'email'), first('activity_ids', 'is_open'), first('activity_ids')], ['name', 'email', 'is_open', 'activity_ids'])
})

test('every list a field is chosen from shows the sign of what each holds', async () => {
  const { ICONS } = await editorPart('kit/icons.js')
  const signs = { Warehouse: ICONS.link, Total: ICONS.number, Status: ICONS.choice }
  const form = '<form><sheet><field name="name"/></sheet></form>'
  const lists = [['screens/AddToScreen.vue', 'form'], ['screens/AddToPaper.vue', 'document'], ['screens/FieldChoice.vue', 'document', { kind: 'fact' }]]
  await inTurn(lists, async ([name, kind, given]) => {
    const { default: choice } = await editorPart(name)
    const html = await pageWith(choice, showing(kind, form), () => {}, given)
    const drawn = Object.fromEntries([...html.matchAll(/<path d="([^"]*)"[^>]*><\/path><\/svg>([^<]+)<\/button>/gu)].map(([, sign, label]) => [label.trim(), sign]))
    assert.deepEqual(Object.keys(signs).map((label) => drawn[label]), Object.values(signs), name)
  })
})

const TOTAL = [['total', '>', 100]]
test('a filter of Studio says what it finds, and its rules can be changed', async () => {
  const [{ default: FilterRules }, { default: NewFilter }] = await Promise.all(['screens/FilterRules.vue', 'screens/NewFilter.vue'].map(editorPart))
  const said = []
  const rules = FilterRules.setup({ model: 'sale.order', conditions: TOTAL }, { expose() {}, emit: (_name, what) => said.push(what) })
  await new Promise(setImmediate)
  assert.match(rules.words.value, /Total/u)
  const before = rules.words.value
  rules.change({ label: 'Total is 5', conditions: [['total', '=', 5]] })
  assert.deepEqual(said, [{ conditions: [['total', '=', 5]], before, words: 'Total is 5' }])
  const open = async (given) => {
    const got = NewFilter.setup({ model: 'sale.order', conditions: given, unnamed: true }, { expose() {}, emit() {} })
    await new Promise(setImmediate)
    return [got.isUnread.value, JSON.stringify(got.group.rules).includes('100'), got.group.rules.length]
  }
  assert.deepEqual(await open(TOTAL), [false, true, 1], 'the window opens with the rules there are')
  assert.deepEqual(await open([['nothing_like_it', '=', 1]]), [true, false, 1], 'and says so where it cannot show them')
  assert.deepEqual(await open(null), [false, false, 1])
})

const FILTER = { do: 'add', where: 'inside', at: { tag: 'search', nth: 1 }, new: { tag: 'filter', name: 'studio_a', conditions: TOTAL } }
for (const [called, wanted] of [['Total is 1', ['Total is 5']], ['Big ones', []]]) {
  test(`new rules give a filter that is called "${called}" ${wanted.length ? 'their words, as before' : 'no other name'}`, async () => {
    const { default: ScreenEdit } = await editorPart('screens/ScreenEdit.vue')
    const screen = showing('search', '<search/>')
    screen.draft.content = [FILTER]
    const arch = markRaw(parseXml(`<search><filter name="studio_a" string="${called}"/></search>`))
    Object.assign(screen, { arch, now: markRaw(whereabouts(screen.shipped, [FILTER])) })
    screen.pick(arch.children[0])
    let next = null
    screen.change = (wish) => (next = wish(screen.homes))
    let got = null
    const panel = await pageWith({ ...ScreenEdit, setup: (props, context) => (got = ScreenEdit.setup(props, context)) }, screen)
    assert.match(panel, /Which records it finds[\s\S]*Change the rules\.\.\./u)
    assert.deepEqual(got.rules.value, TOTAL)
    got.setRules({ conditions: [['total', '=', 5]], before: 'Total is 1', words: 'Total is 5' })
    assert.deepEqual(next.filter((one) => one.do === 'add').map((one) => one.new.conditions), [[['total', '=', 5]]])
    assert.deepEqual(next.filter((one) => one.do === 'set').map((one) => one.value), wanted)
  })
}

// ---- how it looks ----

// What the stylesheets of the editor say of `place`, in one line.
const rules = ['studio.css', 'screens/screens.css', 'screens/canvas.css'].flatMap((name) => readFileSync(new URL(name, EDITOR), 'utf8').split('\n'))
const looksOf = (place) => rules.filter((rule) => rule.startsWith(`${place} {`)).join(' ')
for (const [what, place, wanted] of [
  ['a form or a list has room for two columns while it is arranged, and is as wide as the window in the preview', '.st-screen:not(.looking):is(.kind-form, .kind-list)', /min-width: 600px/u],
  ['the messages of a record leave the form its room', '.st-screen:not(.looking) .f-form.with-chatter', /grid-template-columns: minmax\(0, 1fr\)/u],
  ['the messages of a record stand below its form', '.st-screen:not(.looking) .with-chatter > .chatter', /grid-column: 1; grid-row: auto/u],
  ['the button for hidden columns does not cover the heading under it', '.st-screen:not(.looking) .columns-menu', /display: none/u],
  ['the buttons of a window have the letters of the page', '.st-frame button, :where(.dialog) button', /font: inherit/u],
  ['the second line of a change stands under its first', '.st-changes li', /display: flex/u],
  ['the sign of a document stands beside its name', '.st-kinds a', /display: inline-flex; align-items: center; gap/u],
  ['why a thing is pale is said over the frame of what is picked, which would strike it through', '.st-pale > span', /z-index: 1;.*background: var\(--paper\)/u],
  ['the mark of a change stands where one begins to read', '.st-changed::before', /; inset-inline-start: -7px;/u],
  ['the lock of what was kept to roles stands at the other end, from whichever side one reads', '.st-changed .st-icon', /inset-inline-start: calc\(100% \+ 4px\);.* translate: 0 -50%/u],
]) {
  test(what, () => assert.match(looksOf(place), wanted))
}
test('nothing else makes a screen wider than the window', () => {
  assert.deepEqual(rules.filter((rule) => rule.includes('kind-form') && rule.includes('min-width') && !rule.includes(':not(.looking)')), [])
})

// ---- choosing ----

test('Enter in the search for a screen opens the first that is found', async () => {
  const { default: ScreenPicker } = await editorPart('screens/ScreenPicker.vue')
  const opens = (id) => ({ model: 'ir.actions.act_window', id, res_model: 'sale.order' })
  state.menus = [{ id: 1, name: 'Sales', children: [{ id: 2, name: 'Orders', action: opens(7) }, { id: 3, name: 'Quotations', action: opens(8) }] }]
  const chosen = []
  const picker = ScreenPicker.setup({}, { emit: (_name, id) => chosen.push(id), expose() {} })
  const enter = (find, more = {}) => {
    picker.find.value = find
    picker.openFirst({ isComposing: false, ...more })
  }
  enter('')
  enter('nothing like it')
  enter('quot', { isComposing: true })
  assert.deepEqual(chosen, [])
  enter('quot')
  assert.deepEqual(chosen, ['8'])
  assert.match(await pageWith(ScreenPicker, null, (app) => app.directive('focus', {})), /Quotations/u)
  const drawn = createApp({ render: () => h({ ...ScreenPicker, components: {}, render: templateOf(new URL('screens/ScreenPicker.vue', EDITOR)) }, { onChosen: (id) => chosen.push(id) }) })
  const said = watchDrawing(drawn)
  const page = {}
  drawn.mount(page)
  const box = allIn(page).find((node) => node.tag === 'input')
  box.given['onUpdate:modelValue']('orders')
  box.given.onKeydown({ key: 'a' })
  assert.deepEqual(chosen, ['8'])
  box.given.onKeydown({ key: 'Enter' })
  assert.deepEqual([chosen, said()], [['8', '7'], []], 'the key is heard in the box')
  drawn.unmount()
})

test('what is picked from a list takes the focus to its heading', async () => {
  const { useChoosing } = await editorPart('screens/choosing.js')
  const { head, choose } = useChoosing()
  const done = []
  await choose(() => {
    done.push('picked')
    head.value = { focus: () => done.push('there') }
  })
  assert.deepEqual(done, ['picked', 'there'])
  const screen = showing('form', '<form><field name="name"/></form>')
  screen.pick(screen.arch.children[0])
  const { default: ScreenEdit } = await editorPart('screens/ScreenEdit.vue')
  assert.match(await pageWith(ScreenEdit, screen), /<header class="st-head" tabindex="-1">/u)
})

test('a menu without a form opens with the first screen it has', async () => {
  const studio = { screens_to_open: () => '[]', roles: () => '[]', printed_documents: () => '[]', after: () => '{"roles":{},"views":[]}', look: () => '<list><field name="name"/></list>' }
  studio.work_on = () => JSON.stringify({ published: 0, content: [], draft: null, history: [], state: '', unsure: '' })
  const shown = { views: { list: { id: 5, arch: '<list><field name="name"/></list>' }, search: { id: 6, arch: '<search/>' } } }
  api.action = async (id) => ({ id, name: 'Tags', res_model: `tag.${id}`, view_mode: ['list'], views: [], context: {}, domain: [] })
  api.model = async () => ({ description: 'Tag', fields: Object.values(ORDER), views: shown.views, records: [], values: {}, result: [] })
  api.call = async (_model, _ids, method) => studio[method]()
  const screen = side()
  await screen.open('47')
  assert.deepEqual([screen.kind, screen.kinds.map((one) => one.key)], ['list', ['47', '47.search']], 'its tab is the one that is marked')
  await screen.open('47.search')
  assert.equal(screen.kind, 'search')
  shown.views.form = { id: 7, arch: '<form/>' }
  studio.look = () => '<form/>'
  await screen.open('48')
  assert.deepEqual([screen.kind, screen.kinds.map((one) => one.key)], ['form', ['48', '48.list', '48.search']])
  shown.views = {}
  await assert.rejects(screen.open('49'), /nothing to change/u)
})
