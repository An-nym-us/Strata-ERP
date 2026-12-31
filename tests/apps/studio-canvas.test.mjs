// Tests of the canvas a screen is arranged on in Studio: what is drawn pale because it is not there for the record that is shown, where the
// columns of the lines on a form are, the small bar and the menu at what is picked, and the label that is typed where it stands. Run by
// itself: node --import ./client/tests/client-loader.mjs --test tests/apps/studio-canvas.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { createRenderer, h, ref } from 'vue'
import { createMemoryHistory, createRouter } from 'vue-router'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { passTurns, rememberValues } from '../../client/tests/waiting.js'

// ---- a page to draw on: elements with boxes ----

const [WIDE, ROW, TABLE, COLUMN] = [600, 40, 200, 100] // pixels: of the page, of whatever holds nothing, of every table, of a heading
const classesOf = (given) => (typeof given === 'string' ? given.split(' ') : Array.isArray(given) ? given.flatMap(classesOf) : Object.keys(given || {}).filter((name) => given[name]))
let page = null
class Part {
  constructor(nodeType, tag, text = '') {
    Object.assign(this, { nodeType, tag, text, parent: null, children: [], props: {}, style: {}, box: { top: 0, bottom: 0, left: 0, right: 0 }, offsetWidth: 180, offsetHeight: 36, scrollTop: 0, addEventListener() {}, removeEventListener() {}, scrollIntoView() {}, [Symbol.toStringTag]: 'HTMLElement' }) // by that last word Vue does not follow what is in it
  }

  get nextSibling() {
    return this.parent ? this.parent.children[this.parent.children.indexOf(this) + 1] || null : null
  }

  get inside() {
    return this.children.flatMap((child) => [child, ...child.inside])
  }

  get words() {
    return [this.text, ...this.children.map((child) => child.words)].filter(Boolean).join(' ')
  }

  get dataset() {
    return { key: this.props['data-key'] }
  }

  matches(simple) {
    const [tag, ...classes] = simple.split('.')
    return this.nodeType === 1 && (!tag || this.tag === tag) && classes.every((name) => classesOf(this.props.class).includes(name))
  }

  closest(simple) {
    return this.matches(simple) ? this : this.parent && this.parent.closest(simple)
  }

  // What a selector finds; whether one stands in another directly, it does not ask.
  querySelectorAll(selector) {
    const [last, ...around] = selector.replace(':scope ', '').replaceAll('> ', '').split(' ').reverse()
    return this.inside.filter((one) => one.matches(last) && around.every((outer) => one.parent.closest(outer)))
  }

  querySelector(selector) {
    return this.querySelectorAll(selector)[0] || null
  }

  contains(one) {
    return this === one || this.inside.includes(one)
  }

  getBoundingClientRect() {
    page.layOut(0)
    return { ...this.box, width: this.box.right - this.box.left, height: this.box.bottom - this.box.top }
  }

  // Puts all that is drawn under each other and the headings of a table beside each other, from where one begins to read, and gives how
  // far down that goes. What lies over the page takes no room.
  layOut(top) {
    const isOver = ['st-glass', 'st-thing-bar', 'st-thing-menu', 'st-rename'].some((name) => this.matches(`.${name}`))
    let bottom = top
    if (this.tag === 'table') {
      bottom = top + TABLE
      this.querySelectorAll('th').forEach((head, nth) => {
        const from = globalThis.readFrom === 'rtl' ? WIDE - ((nth + 1) * COLUMN) : nth * COLUMN
        head.box = { left: from, right: from + COLUMN, top, bottom: top + 30 }
      })
    } else if (!isOver) {
      this.children.forEach((child) => (bottom = child.layOut(bottom)))
      bottom = this.nodeType === 1 && bottom === top ? top + ROW : bottom
    }
    this.box = { left: 0, right: WIDE, top, bottom }
    return bottom
  }

  focus() {
    globalThis.document.activeElement = this
  }

  blur() {
    globalThis.document.activeElement = globalThis.document.body
    this.props.onBlur?.({ target: this })
  }

  select() {
    this.isChosen = true
  }
}
const takeOut = (part) => {
  part.parent?.children.splice(part.parent.children.indexOf(part), 1)
  part.parent = null
}
const { createApp } = createRenderer({
  insert(part, holder, before = null) {
    takeOut(part)
    holder.children.splice(before ? holder.children.indexOf(before) : holder.children.length, 0, part)
    part.parent = holder
  },
  remove: takeOut,
  createElement: (tag) => new Part(1, tag),
  createText: (text) => new Part(3, '', text),
  createComment: () => new Part(8, ''),
  setText: (part, text) => (part.text = text),
  setElementText(part, text) {
    Object.assign(part, { children: [], text })
  },
  parentNode: (part) => part.parent,
  nextSibling: (part) => part.nextSibling,
  querySelector: () => globalThis.document.body,
  patchProp(part, name, _before, value) {
    part.props[name] = value
  },
})

// ---- the browser round it, and a server that knows one order ----

let sayDrawn = null // tells the canvas that something came or went on the page
const heard = new Map() // what the window is listened to for -> the listeners
const kept = new Map() // what the browser remembers
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: (key) => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value) } })
Object.assign(globalThis, {
  Node: { ELEMENT_NODE: 1 },
  fetch: () => Promise.reject(new Error('no server')),
  window: { location: { hash: '' }, addEventListener() {}, removeEventListener() {} },
  location: { hash: '#/screens/47' },
  innerWidth: 1000,
  innerHeight: 1000,
  getComputedStyle: ({ nodeType }) => ({ direction: nodeType && globalThis.readFrom }), // of nothing it throws, as in a browser
  requestAnimationFrame: (work) => setImmediate(work),
  cancelAnimationFrame: clearImmediate,
  matchMedia: () => ({ matches: false, addEventListener() {}, removeEventListener() {} }),
  addEventListener(name, told, how = {}) {
    heard.set(name, [...(heard.get(name) || []), told])
    how.signal?.addEventListener('abort', () => heard.set(name, heard.get(name).filter((one) => one !== told)))
  },
  removeEventListener() {},
  ResizeObserver: function ResizeObserver() {
    return { observe() {}, disconnect() {} }
  },
  MutationObserver: function MutationObserver(told) {
    sayDrawn = told
    return { observe() {}, disconnect() {} }
  },
})

const editorPart = (name) => import(new URL(`../../apps/studio/editor/src/${name}`, import.meta.url).href)
const { EditableCardNode, EditableNode } = await editorPart('screens/EditableNode.js')
const { default: ChatterPlace } = await editorPart('screens/ChatterPlace.vue')
const { default: ScreenCanvas } = await editorPart('screens/ScreenCanvas.vue')
const { giveSide } = await editorPart('kit/own-side.js')
const { side } = await editorPart('screens/side.js')
const { asHomes, drawnFrom } = await editorPart('screens/homes.js')
const { nodeAt } = await editorPart('screens/places.js')
const { useParts } = await import('@client/parts.js')
const { api, session } = await import('@client/server/api.js')
const { forgetFields } = await import('@client/shared/exchange.js')
const { handOverParts } = await import('@client/shared/own-parts.js')
const { answer, state, viewsChanged } = await import('@client/shared/store.js')
const { parseXml } = await import('@client/views/xml.js')

const named = (...all) => all.map(([name, label, type = 'char', more = {}]) => ({ name, label, type, searchable: true, sortable: true, ...more }))
const FIELDS = {
  order: named(['name', 'Number'], ['email', 'E-mail'], ['reason', 'Reason'], ['state', 'Status', 'selection', { selection: [{ value: 'draft', label: 'Quotation' }, { value: 'done', label: 'Done' }] }], ['line_ids', 'Lines', 'one2many', { model: 'order.line', inverse: 'order_id' }]),
  'order.line': named(['order_id', 'Order', 'many2one', { model: 'order' }], ['name', 'Text'], ['amount', 'Amount', 'float'], ['price', 'Price', 'float'], ['sequence', 'Sequence', 'integer'], ['tag_ids', 'Tags', 'many2many', { model: 'tag' }]),
}
const xmlOf = (node) => (node.tag ? `<${node.tag}${Object.entries(node.attrs).map(([name, value]) => ` ${name}="${value}"`).join('')}>${node.children.map(xmlOf).join('')}</${node.tag}>` : node.text)
// The form with these changes. A rule of Studio's is one comparison here.
function formWith(shipped, changes) {
  const arch = drawnFrom(shipped, asHomes(shipped, changes))
  for (const { what, attribute, rules: [[field, , [value]]] } of changes.filter((one) => one.do === 'when')) {
    nodeAt(arch, what).attrs[attribute] = `not(${field} == '${value}')`
  }
  return xmlOf(arch)
}
const ORDER = { id: 7, name: 'S00007', email: 'a@example.com', reason: 'Late', state: 'draft', line_ids: [5] }
let asked = [] // what was asked of the server for records

beforeEach(() => {
  kept.clear()
  heard.clear()
  forgetFields()
  viewsChanged()
  asked = []
  sayDrawn = null
  page = new Part(1, 'main')
  page.props.class = 'st-canvas'
  Object.assign(globalThis, { readFrom: 'ltr', document: { documentElement: { dataset: {}, classList: { add() {}, toggle() {}, remove() {} } }, body: new Part(1, 'body'), querySelector: (selector) => (selector === '.st-canvas' ? page : page.querySelector(selector)) } })
  globalThis.document.activeElement = globalThis.document.body
  globalThis.document.body.classList = { add() {}, remove() {} }
  globalThis.document.createElement = (tag) => Object.assign(new Part(1, tag), { remove() {} })
  globalThis.document.body.append = () => {}
  session.user = { uid: 2 }
  Object.assign(state, { message: null, names: {} })
})

// Until all is drawn, and the canvas was told of it.
async function rest() {
  await passTurns(20)
  sayDrawn?.()
  await passTurns(10)
}
// What the window hears of the pointer, wherever that is.
const sayToWindow = (told, event) => (heard.get(told) || []).forEach((one) => one(event))
async function tell(told, event) {
  sayToWindow(told, event)
  await rest()
}
// The page of Studio with this side open and `draw()` on it.
const frameOf = (screen, draw) =>
  createApp({
    name: 'FrameOfTest',

    setup(_props, { expose }) {
      expose({})
      giveSide(() => screen)
      return draw
    },
  })
// Opens a screen the app ships as `xml`, drawn with the client's own parts and the glass over it. `kind`: what it is; `changes`: what
// somebody arranged on it; `later`: the views that come after Studio's; `beside(screen)`: what is drawn at the same time as the canvas.
async function openCanvas(xml, { kind = 'form', changes = [], order = ORDER, later = () => [], needs = () => [], beside = () => null } = {}) {
  const shipped = parseXml(xml)
  const orders = order ? [order, { ...ORDER, id: 8, name: 'S00008', state: 'done' }] : []
  const number = { form: 47, search: 48, kanban: 49 }[kind] // the client keeps what an action says
  api.action = async () => ({ id: number, name: 'Orders', res_model: 'order', view_mode: ['list', kind].filter((one) => one !== 'form'), views: [], search_view_id: 3, domain: [], context: {} })
  api.model = async (model, action, body) => {
    asked.push([model, action, body])
    const records = model === 'order' ? orders : [{ id: 5, name: 'One', amount: 2, price: 3, sequence: 1 }]
    switch (action) {
      case 'get_views':
        return { fields: FIELDS[model], may: { create: true, write: true, unlink: true }, views: { list: { id: 9, arch: '<list><field name="name"/></list>' }, form: { id: 5, arch: '<form/>' }, search: { id: 3, arch: '<search/>' }, [kind]: { id: 6, arch: xml } } }
      case 'fields_get':
        return { fields: FIELDS[model] }
      case 'name_search':
        return { result: body.domain[0][2].map((id) => [id, orders.find((one) => one.id === id)?.name]) }
      case 'read':
        return { records: records.filter((one) => body.ids.includes(one.id)) }
      default:
        return { records: records.slice(0, 1), count: 1, values: {} }
    }
  }
  const answers = {
    printed_documents: () => '[]',
    roles: () => '[]',
    look: ([, wanted]) => formWith(shipped, JSON.parse(wanted)),
    after: ([, wanted]) => JSON.stringify({ roles: {}, views: later(formWith(shipped, JSON.parse(wanted))) }),
    needed_by: ([, wanted]) => JSON.stringify(needs(JSON.parse(wanted))),
    work_on: () => JSON.stringify({ published: 1, content: changes, draft: null, history: [], state: '', unsure: '' }),
    keep_draft: () => 'mark',
  }
  api.call = async (_model, _ids, method, args) => {
    if (!answers[method]) {
      throw new Error(`nobody answers ${method}`)
    }
    return answers[method](args)
  }
  const screen = side()
  await screen.open(kind === 'form' ? `${number}` : `${number}.${kind}`)
  const said = []
  const isThere = ref(true)
  const app = frameOf(screen, () => (isThere.value ? [h(ScreenCanvas), beside(screen)] : null))
  app.config.warnHandler = (words) => said.push(words)
  useParts(app)
  app.use(createRouter({ history: createMemoryHistory(), routes: [{ path: '/:any(.*)*', component: { render: () => null } }] }))
  handOverParts(app, { FormNode: EditableNode, KanbanNode: EditableCardNode, ChatterPanel: ChatterPlace })
  app.mount(page)
  await rest()
  const glass = () => page.querySelector('.st-glass')
  const eventAt = (x, y, more) => ({ clientX: x, clientY: y, button: 0, pointerType: 'mouse', target: glass(), preventDefault() {}, stopPropagation() {}, ...more })
  // A click of the mouse, as the browser tells it: what has the keys loses them by the press, which is over before the click comes.
  const click = async (x, y, more) => {
    const event = eventAt(x, y, more)
    glass().props.onPointerdown(event)
    sayToWindow('pointerup', { ...event, type: 'pointerup' })
    glass().props.onClick(event)
    await rest()
  }
  const middleOf = (words) => {
    const part = page.querySelector('.st-screen').inside.filter((one) => one.nodeType === 1 && one.words.trim() === words && !one.closest('.st-glass') && !one.closest('.st-thing-bar')).at(-1)
    assert.ok(part, `"${words}" is not on the page`)
    const { left, right, top, bottom } = part.getBoundingClientRect()
    return [(left + right) / 2, (top + bottom) / 2]
  }
  return {
    screen, click, eventAt, glass,
    clickOn: (words, more) => click(...middleOf(words), more),
    middleOf,
    press: async (key, target = globalThis.document.body) => {
      const isTaken = screen.key({ key, target })
      await rest()
      return isTaken
    },
    input: () => page.querySelector('.st-rename'),
    bar: () => page.querySelector('.st-thing-bar'),
    acts: () => page.querySelector('.st-thing-bar')?.children.filter((one) => one.tag === 'button').slice(1, -1).map((one) => one.props.title) || null,
    menu: () => globalThis.document.body.querySelector('.st-thing-menu')?.children.filter((one) => one.tag === 'button') || null,
    pale: () => page.querySelectorAll('.st-pale').map((one) => one.words.trim()),
    words: () => page.querySelector('.st-screen').children[0].words.replace(/\s+/gu, ' '),
    picked: () => screen.picked && screen.nameNow(screen.picked),
    changed: () => screen.homes.map(({ do: does, what, attribute, value }) => [does, what.name, attribute, value].filter((one) => one !== undefined).join(' ')),
    // To another side of Studio and back: the screen is as it was, and drawn anew.
    goAndReturn: async () => {
      isThere.value = false
      await rest()
      isThere.value = true
      await rest()
    },
    close: () => {
      app.unmount()
      assert.deepEqual(said, [])
    },
  }
}


// ---- what is not there for the record that is shown ----

const ONLY_DONE = { do: 'when', what: { tag: 'field', name: 'reason', nth: 1 }, attribute: 'invisible', rules: [['state', 'in', ['done']]] }
const PLAIN = '<form><sheet><group name="g"><field name="name"/><field name="email"/><field name="reason"/></group></sheet></form>'

test('what Studio shows only at times is drawn pale where it is not there for the record, and as it is in the preview', async () => {
  const canvas = await openCanvas(PLAIN, { changes: [ONLY_DONE] })
  assert.match(canvas.words(), /Number E-mail Reason/u)
  assert.deepEqual(canvas.pale(), [''], 'that one alone')
  await canvas.clickOn('Reason')
  assert.deepEqual([canvas.picked(), canvas.pale()], ['Reason', ['Not shown for this record']], 'why it is pale is said where one looks at it')
  canvas.screen.looking = true
  await rest()
  assert.doesNotMatch(canvas.words(), /Reason/u)
  canvas.close()
})

test('with a record the condition holds for nothing is pale, and the form shows that record', async () => {
  const canvas = await openCanvas(PLAIN, { changes: [ONLY_DONE] })
  const line = () => page.querySelector('.st-shown')?.words
  assert.match(line(), /Shown with S00007 +Another record/u)
  await canvas.screen.documents.show(8)
  await rest()
  assert.match(line(), /S00008/u)
  assert.deepEqual([canvas.pale(), page.querySelectorAll('input').map((one) => one.props.value)], [[], ['S00008', 'a@example.com', 'Late']])
  page.querySelector('.st-shown').querySelector('button').props.onClick()
  await rest()
  assert.match(globalThis.document.body.words, /nothing in the record is changed/u)
  assert.equal(globalThis.document.activeElement, globalThis.document.body.querySelector('input'), 'one can type at once which record')
  canvas.close()
})

test('what the app hides for the record is there while it is picked, with all it stands in, and no longer', async () => {
  const hidden = 'invisible="state == \'draft\'"'
  const canvas = await openCanvas(`<form><group name="first"><field name="name"/></group><group name="g" ${hidden}><field name="email"/><field name="reason" ${hidden}/></group><group name="other" ${hidden}><field name="state"/></group></form>`)
  assert.doesNotMatch(canvas.words(), /E-mail|Reason|Status/u)
  const pick = async (name) => {
    canvas.screen.pick(canvas.screen.standing().find((one) => one.label === name).node)
    await rest()
  }
  await pick('Reason')
  assert.match(canvas.words(), /E-mail Reason/u)
  assert.doesNotMatch(canvas.words(), /Status/u, 'what is beside it stays away')
  assert.deepEqual([canvas.pale().length, canvas.bar() !== null], [2, true])
  await canvas.clickOn('Number')
  assert.doesNotMatch(canvas.words(), /E-mail|Reason/u)
  assert.deepEqual(canvas.pale(), [])
  canvas.close()
})

test('why a small thing is pale is said beside it, where there is room', async () => {
  const { default: PointingGlass } = await editorPart('screens/PointingGlass.vue')
  const { screen, ...canvas } = await openCanvas(PLAIN)
  canvas.close()
  const placeOf = (left, right) => {
    const box = { left, right, top: 0, bottom: 30 }
    const holder = new Part(1, 'div')
    const app = frameOf(Object.assign(screen, { kind: 'document' }), () => h(PointingGlass, { pointing: { pale: [box], over: box, frame: () => null } })) // of a document, so that there is no bar
    app.mount(holder)
    const [said] = holder.querySelectorAll('span')
    app.unmount()
    return [said.words.trim(), ...classesOf(said.props.class)].join(' ').trim()
  }
  const words = 'Not shown for this record'
  assert.deepEqual([placeOf(0, 419), placeOf(169, 300), placeOf(170, 300), placeOf(0, 420), placeOf(500, 920)], [`${words} at-right`, `${words} at-right`, `${words} at-left`, words, words])
})

test('a column of the lines is never pale: its condition is about each line', async () => {
  const what = { tag: 'field', name: 'amount', lines: 'line_ids', nth: 1 }
  const canvas = await openCanvas('<form><field name="line_ids"><list><field name="name"/><field name="amount"/></list></field></form>', { changes: [{ do: 'when', what, attribute: 'invisible', rules: [['state', 'in', ['done']]] }] })
  await canvas.clickOn('Amount')
  assert.deepEqual([canvas.picked(), canvas.screen.picked.lines, canvas.pale()], ['Amount', 'line_ids', []])
  canvas.close()
})

test('what is hidden at any time is not drawn, also while it is picked', async () => {
  await inTurn(['1', 'True'], async (always) => {
    const canvas = await openCanvas(`<form><group><field name="name"/><field name="email" invisible="${always}"/></group></form>`)
    await canvas.clickOn('Number') // where a name was typed before is no place for this one
    await canvas.press('F2')
    await canvas.press('Escape')
    canvas.screen.pick(canvas.screen.arch.children[0].children[1])
    await rest()
    assert.doesNotMatch(canvas.words(), /E-mail/u)
    assert.deepEqual([canvas.picked(), canvas.bar(), canvas.pale()], ['E-mail', null, []])
    await canvas.press('F2')
    assert.deepEqual([canvas.input(), canvas.screen.typing], [null, null])
    assert.match(state.message.text, /Its label can be typed in the panel/u)
    canvas.close()
  })
})

const TABS = (first) => `<form><notebook><page name="one" string="First" ${first}><group><field name="email"/></group></page><page name="two" string="Second"><group><field name="name"/></group></page><page name="three" string="Third"><group><field name="reason"/></group></page></notebook></form>`
test('the second tab is the second one, whether the first is not drawn or drawn pale', async () => {
  const hidden = 'invisible="state == \'draft\'"'
  const canvas = await openCanvas(TABS(hidden))
  const tabs = () => page.querySelectorAll('.tab').map((one) => one.words)
  assert.deepEqual(tabs(), ['Second', 'Third'])
  // The tabs of this page stand under each other.
  await canvas.clickOn('Third')
  assert.deepEqual([canvas.picked(), page.querySelector('.tab-page').words.trim()], ['Third', 'Reason'])
  canvas.screen.pick(canvas.screen.arch.children[0].children[0])
  await rest()
  assert.deepEqual([tabs(), canvas.pale().length, page.querySelector('.tab-page').words.trim()], [['First', 'Second', 'Third'], 1, 'E-mail'])
  await canvas.clickOn('Second')
  assert.deepEqual([tabs(), canvas.picked()], [['Second', 'Third'], 'Second'])
  canvas.close()
})

test('what is picked from the list in the panel is on a tab that opens', async () => {
  const canvas = await openCanvas(TABS(''))
  canvas.screen.pick(canvas.screen.standing().find((one) => one.label === 'Reason').node)
  await rest()
  assert.equal(page.querySelector('.tab-page').words.trim(), 'Reason')
  assert.ok(canvas.bar())
  canvas.close()
})

// Takes something new from the panel to this place on the screen; gives where the line stood that showed the place.
async function letGo(canvas, element, x, y) {
  const { takeUp } = await editorPart('kit/dragging.js')
  takeUp(canvas.eventAt(900, 900), canvas.screen.dragNew(element, element.name))
  await tell('pointermove', canvas.eventAt(x, y))
  const line = page.querySelector('.st-landing')?.props.style
  await tell('pointerup', canvas.eventAt(x, y, { type: 'pointerup' }))
  return line && Number.parseFloat(line.top) + page.querySelector('.st-screen').getBoundingClientRect().top
}
// What was put on the screen: which, how, and beside or in what.
const putThere = (canvas) => canvas.screen.draft.content.filter((one) => one.do === 'add').map(({ new: { tag }, where, at }) => [tag, where, at.name])
const [STATUS, GROUP] = [{ tag: 'field', name: 'state' }, { tag: 'group', name: 'studio_group' }]
const openPage = () => page.querySelectorAll('.tab-page').at(-1).getBoundingClientRect()
const FILLED = '<form><group name="g"><field name="name"/></group><notebook><page name="one" string="First"/><page name="two" string="Second"><field name="email"/><field name="reason"/></page></notebook></form>'

test('what is let go on the empty page of a tab stands in that tab, whatever it is', async () => {
  await inTurn([STATUS, GROUP], async (element) => {
    const canvas = await openCanvas(FILLED)
    const { top, bottom } = openPage()
    const line = await letGo(canvas, element, 300, (top + bottom) / 2)
    assert.deepEqual(putThere(canvas), [[element.tag, 'inside', 'one']])
    assert.ok(line > top && line < bottom, 'the place is shown where one looks')
    assert.equal(page.querySelector('.tab.on').words, 'First')
    canvas.close()
  })
})

test('on a page with things it stands before, between or after them', async () => {
  const places = [[0.05, 'before', 'email'], [0.55, 'before', 'reason'], [0.95, 'after', 'reason']] // how far down the page
  await inTurn([STATUS, GROUP].flatMap((element) => places.map((place) => [element, ...place])), async ([element, down, where, beside]) => {
    const canvas = await openCanvas(FILLED)
    await canvas.clickOn('Second')
    const { top, bottom } = openPage()
    await letGo(canvas, element, 300, top + (down * (bottom - top)))
    assert.deepEqual(putThere(canvas), [[element.tag, where, beside]])
    canvas.close()
  })
})

test('of tabs on the page of a tab the inner one takes what is let go on it, and a click on the page picks what it picked before', async () => {
  const canvas = await openCanvas('<form><notebook><page name="outer" string="Outer"><notebook name="book"><page name="inner" string="Inner"/><page name="last" string="Last"/></notebook></page></notebook></form>')
  const { top } = openPage()
  await canvas.click(300, top + 5)
  assert.deepEqual([canvas.screen.picked.tag, canvas.screen.picked.name], ['notebook', 'book'])
  await letGo(canvas, STATUS, 300, top + 5)
  assert.deepEqual(putThere(canvas), [['field', 'inside', 'inner']])
  canvas.close()
})

test('what a later view made a tab of is no place for anything, and has one lock', async () => {
  const later = (arch) => [{ app: 'sale', name: 'sale.view', roles: {}, arch: arch.replace('<notebook>', '<notebook><page name="theirs" string="Theirs"></page>') }]
  const canvas = await openCanvas(FILLED, { later })
  assert.equal(page.querySelector('.tab.on').words, 'Theirs')
  const { top } = openPage()
  await letGo(canvas, STATUS, 300, top + 5)
  assert.deepEqual([putThere(canvas), page.querySelectorAll('.st-locked').length], [[], 1])
  canvas.close()
})

test('a click in the panel puts a field or a group on the tab that is picked, and another tab after it', async () => {
  const wanted = [[STATUS, ['field', 'inside', 'one']], [GROUP, ['group', 'inside', 'one']], [{ tag: 'page', name: 'studio_tab' }, ['page', 'after', 'one']]]
  await inTurn(wanted, async ([element, put]) => {
    const canvas = await openCanvas(FILLED)
    await canvas.clickOn('First')
    canvas.screen.add(element)
    await rest()
    assert.deepEqual(putThere(canvas), [put])
    canvas.close()
  })
})

test('a new tab is open at once, so that the next click fills it', async () => {
  await inTurn([FILLED, '<form><sheet><group name="g"><field name="name"/></group></sheet></form>'], async (xml) => {
    const canvas = await openCanvas(xml)
    canvas.screen.add({ tag: 'page', name: 'studio_tab' })
    await rest()
    assert.deepEqual([canvas.picked(), page.querySelector('.tab.on').words, canvas.input()], ['New tab', 'New tab', null])
    canvas.screen.add(STATUS)
    await rest()
    assert.deepEqual(putThere(canvas).at(-1), ['field', 'inside', 'studio_tab'])
    assert.match(page.querySelector('.tab-page').words, /Quotation/u)
    canvas.close()
  })
})

// ---- the columns of the lines ----

const lines = (columns, more = '') => `<form><field name="name"/><field name="line_ids"><list ${more}>${columns}</list></field></form>`
const THREE = '<field name="name"/><field name="amount"/><field name="price"/>'
const BUTTONS = '<header><button name="go" type="object" string="Go"/></header>'
const TABLES = {
  'three columns': [lines(THREE), {}, ['Text', 'Amount', 'Price']],
  'boxes to tick': [lines(BUTTONS + THREE), {}, ['Text', 'Amount', 'Price']],
  'a grip, and a last cell to take lines out': [lines(`<field name="sequence" widget="handle"/>${THREE}`, 'editable="bottom"'), {}, ['Text', 'Amount', 'Price']],
  'columns that say nothing here': [lines(`<field name="order_id"/><field name="tag_ids"/>${THREE}`), {}, ['Text', 'Amount', 'Price']],
  'one the person took off, one that is hidden at first': [lines('<field name="name"/><field name="amount" optional="show"/><field name="price" optional="hide"/><field name="sequence"/>'), { amount: false }, ['Text', 'Sequence']],
  'one the order hides': [lines('<field name="name"/><field name="amount" column_invisible="parent.state == \'draft\'"/><field name="price"/>'), {}, ['Text', 'Price']],
}
Object.entries(TABLES).forEach(([what, [xml, ticked, words]]) => {
  test(`a click on a column of the lines picks that column: ${what}`, async () => {
    await inTurn(['ltr', 'rtl'], async (readFrom) => {
      globalThis.readFrom = readFrom
      kept.set('strata.columns', JSON.stringify({ 'order/line_ids': ticked }))
      const canvas = await openCanvas(xml)
      const { screen } = canvas
      await inTurn(words, async (word) => {
        const [x, y] = canvas.middleOf(word)
        await canvas.click(x, y + 100)
        assert.deepEqual([screen.picked.lines, screen.nameNow(screen.picked)], ['line_ids', word], `${readFrom}: also far below its heading`)
      })
      canvas.close()
    })
  })
})

test('a click beside the columns picks the whole table, which is what is outlined there', async () => {
  const canvas = await openCanvas(lines(BUTTONS + THREE))
  const { top } = page.querySelector('table').getBoundingClientRect()
  canvas.glass().props.onPointermove(canvas.eventAt(WIDE - 5, top + 50))
  await rest()
  const outline = page.querySelector('.st-over').props.style
  const [field, paper] = ['.lines', '.st-screen'].map((one) => page.querySelector(one).getBoundingClientRect())
  assert.deepEqual([outline.top, outline.height], [`${field.top - paper.top}px`, `${field.height}px`], 'the field with all that stands in it, and not its table alone')
  await canvas.click(WIDE - 5, top + 50)
  assert.deepEqual([canvas.screen.picked.tag, canvas.screen.picked.name], ['field', 'line_ids'])
  // Nor is a column whatever stands over the table or under it, such as the buttons for the lines that are ticked.
  await canvas.clickOn('Amount')
  await canvas.click(COLUMN + 5, canvas.middleOf('Go')[1])
  assert.deepEqual([canvas.screen.picked.tag, canvas.screen.picked.name, canvas.screen.picked.lines], ['field', 'line_ids', undefined])
  canvas.close()
})

test('a column is taken by its name in the bar and put beside another one of its own table', async () => {
  const canvas = await openCanvas(lines(THREE))
  await canvas.clickOn('Price')
  const [x, y] = canvas.middleOf('Amount')
  const name = canvas.bar().children.find((one) => one.tag === 'button')
  const isSeen = () => canvas.bar().props.style.find?.((one) => one.visibility)?.visibility ?? canvas.bar().props.style.visibility
  name.props.onPointerdown(canvas.eventAt(400, 10))
  assert.equal(isSeen(), 'visible')
  await tell('pointermove', canvas.eventAt(x - 20, y))
  assert.equal(isSeen(), 'hidden', 'the bar is out of the way')
  await tell('pointerup', canvas.eventAt(x - 20, y, { type: 'pointerup' }))
  assert.equal(isSeen(), 'visible')
  assert.deepEqual(canvas.screen.draft.content, [{ do: 'move', what: { tag: 'field', name: 'price', lines: 'line_ids', nth: 1 }, where: 'before', at: { tag: 'field', name: 'amount', lines: 'line_ids', nth: 1 } }])
  assert.deepEqual(page.querySelectorAll('th').map((one) => one.words.trim()), ['Text', 'Price', 'Amount'])
  canvas.close()
})

test('a column that was just put there has the values of the lines', async () => {
  const canvas = await openCanvas(lines('<field name="name"/>'))
  asked = []
  canvas.screen.add({ tag: 'field', name: 'price' }, 'inside', { tag: 'list', lines: 'line_ids', nth: 1 })
  await rest()
  assert.deepEqual(asked.filter(([model, action]) => model === 'order.line' && action === 'read').map(([, , { fields }]) => fields.includes('price')), [true])
  canvas.close()
})

// ---- another name, where it stands ----

// How often it was asked who needs the old name: once for every name that was kept.
function countRenamed({ screen }) {
  const { renamed } = screen
  const times = []
  screen.renamed = (before, home) => {
    times.push(home)
    return renamed(before, home)
  }
  return () => times.length
}
const type = (canvas, words) => canvas.input().props.onInput({ target: { value: words } })
const key = async (canvas, name, more = {}) => {
  canvas.input().props.onKeydown({ key: name, preventDefault() {}, ...more })
  await rest()
}
test('a press on the screen takes the keys from the panel, so that they are for what is picked', async () => {
  const canvas = await openCanvas(PLAIN)
  globalThis.document.activeElement = new Part(1, 'button')
  await canvas.clickOn('E-mail')
  assert.equal(globalThis.document.activeElement, globalThis.document.body)
  canvas.close()
})

test('a second click, a second tap, F2 or Enter on what is picked opens its label, with all of it chosen', async () => {
  const ways = {
    'a double click': async (canvas) => {
      await canvas.clickOn('E-mail')
      assert.equal(canvas.input(), null, 'the first one only picks')
      await canvas.clickOn('E-mail')
    },
    'a finger': async (canvas) => {
      await canvas.clickOn('E-mail', { pointerType: 'touch' })
      assert.equal(canvas.input(), null)
      await canvas.clickOn('E-mail', { pointerType: 'touch' })
    },
    'F2': async (canvas) => {
      await canvas.clickOn('E-mail')
      assert.equal(await canvas.press('F2', new Part(1, 'button')), true)
    },
    'Enter': async (canvas) => {
      await canvas.clickOn('E-mail')
      assert.equal(await canvas.press('Enter', new Part(1, 'button')), false, 'a button that has the keys is pressed by it')
      assert.equal(canvas.input(), null)
      await canvas.press('Enter')
    },
    'the pencil': async (canvas) => {
      await canvas.clickOn('E-mail')
      canvas.bar().querySelectorAll('button').find((one) => one.props.title === 'Rename').props.onClick()
      await rest()
    },
  }
  await inTurn(Object.entries(ways), async ([what, open]) => {
    const canvas = await openCanvas(PLAIN)
    await open(canvas)
    assert.deepEqual([canvas.input()?.props.value, canvas.input()?.isChosen, globalThis.document.activeElement === canvas.input(), canvas.bar()], ['E-mail', true, true, null], what)
    canvas.close()
  })
})

test('Enter or a click elsewhere keeps the new name in one step, and Escape gives it up', async () => {
  const ends = {
    'Enter': [async (canvas) => {
      let isTaken = false
      await key(canvas, 'Enter', { preventDefault: () => (isTaken = true) })
      assert.ok(isTaken, 'or it would press what has the keys next')
    }, ['set email string Post'], 'Post'],
    'a click on something else': [(canvas) => canvas.clickOn('Number'), ['set email string Post'], 'Number'],
    'a click on the thing itself': [(canvas) => canvas.clickOn('E-mail'), ['set email string Post'], 'Post'],
    'a press in the panel': [async (canvas) => {
      canvas.input().blur()
      await rest()
    }, ['set email string Post'], 'Post'],
    'something else that is picked by a program': [async ({ screen }) => {
      screen.pick(screen.arch)
      await rest()
    }, ['set email string Post'], 'Whole form with "Number"'],
    'Escape': [(canvas) => key(canvas, 'Escape'), [], 'E-mail'],
  }
  await inTurn(Object.entries(ends), async ([what, [end, changed, picked]]) => {
    const canvas = await openCanvas(PLAIN)
    await canvas.clickOn('E-mail')
    await canvas.press('F2')
    const timesRenamed = countRenamed(canvas)
    type(canvas, 'Po')
    type(canvas, ' Post ')
    await key(canvas, 'Enter', { isComposing: true })
    await key(canvas, 'Enter', { repeat: true })
    await key(canvas, 'Delete', { preventDefault: () => assert.fail('it takes a letter away') })
    assert.deepEqual([canvas.input() !== null, canvas.changed()], [true, []], 'nothing is written while it is typed')
    await end(canvas)
    assert.deepEqual([canvas.input(), canvas.changed(), canvas.picked(), timesRenamed()], [null, changed, picked, changed.length], what)
    canvas.screen.draft.undo()
    await rest()
    assert.deepEqual(canvas.changed(), [], 'one step')
    canvas.close()
  })
})

test('a name that is left as it was changes nothing, and without one a field has its own again', async () => {
  const typeName = async (xml, name, words, changes = []) => {
    const canvas = await openCanvas(xml, { changes })
    await canvas.clickOn(name)
    await canvas.press('F2')
    const { placeholder } = canvas.input().props
    const timesRenamed = countRenamed(canvas)
    type(canvas, words)
    await key(canvas, 'Enter')
    const told = [canvas.changed(), placeholder, timesRenamed()]
    canvas.close()
    return told
  }
  const called = '<form><group><field name="email" string="Post"/></group></form>'
  const mine = [{ do: 'set', what: { tag: 'field', name: 'email', nth: 1 }, attribute: 'string', value: 'Mine' }]
  assert.deepEqual(await typeName(PLAIN, 'E-mail', 'E-mail'), [[], 'E-mail', 0])
  assert.deepEqual(await typeName(PLAIN, 'E-mail', ''), [[], 'E-mail', 0], 'it has its own name already')
  assert.deepEqual(await typeName(called, 'Post', '  '), [['set email string '], 'E-mail', 1])
  assert.deepEqual(await typeName(called, 'Mine', 'Post', mine), [[], 'E-mail', 1], 'as the app has it: nothing is left to say')
  // A button, a tab or a filter without a name would show the one the program knows it by.
  const button = '<form><header><button name="go" type="object" string="Confirm"/></header></form>'
  assert.deepEqual(await typeName(button, 'Confirm', ''), [[], 'Confirm', 0])
  assert.deepEqual(await typeName(button, 'Yes', '', [{ do: 'set', what: { tag: 'button', name: 'go', nth: 1 }, attribute: 'string', value: 'Yes' }]), [[], 'Confirm', 1], 'it is called again as the app has it')
  const added = [{ do: 'add', new: { tag: 'button', name: 'studio_go', does: 'open' }, where: 'inside', at: { tag: 'header', nth: 1 } }, { do: 'set', what: { tag: 'button', name: 'studio_go', nth: 1 }, attribute: 'string', value: 'Mine' }]
  assert.deepEqual(await typeName(button, 'Mine', '', added), [['add studio_go', 'set studio_go string Mine'], '', 0], 'one of Studio keeps the name it has')
})

test('what is typed is kept for the screen it was typed on alone', async () => {
  // Another screen has the draft, or is on its way.
  await inTurn([({ draft }) => (draft.thing = 99), (screen) => (screen.address = '')], async (leave) => {
    const canvas = await openCanvas(PLAIN)
    await canvas.clickOn('E-mail')
    await canvas.press('F2')
    type(canvas, 'Post')
    leave(canvas.screen)
    canvas.screen.typing = null
    await rest()
    assert.deepEqual([canvas.input(), canvas.changed()], [null, []])
    canvas.close()
  })
})

test('the box stays while the screen is drawn anew under it', async () => {
  const canvas = await openCanvas(PLAIN)
  await canvas.clickOn('E-mail')
  await canvas.press('F2')
  type(canvas, 'Post')
  const putBack = rememberValues(Part.prototype, 'getBoundingClientRect')
  Part.prototype.getBoundingClientRect = () => ({ left: 0, right: 0, top: 0, bottom: 0, width: 0, height: 0 }) // nothing stands there for a moment
  await rest()
  assert.equal(canvas.input()?.props.value, 'Post')
  putBack()
  await rest()
  await key(canvas, 'Enter')
  assert.deepEqual(canvas.changed(), ['set email string Post'])
  canvas.close()
})

test('the box is as wide as what it is typed for, within bounds, and stays on the screen', async () => {
  const { default: RenameHere } = await editorPart('screens/RenameHere.vue')
  const canvas = await openCanvas(PLAIN)
  const { screen } = canvas
  await canvas.clickOn('E-mail')
  const placeOf = (box, fromRight = false) => {
    screen.typing = screen.picked
    let got = null
    const watched = { ...RenameHere, setup: (props, context) => (got = RenameHere.setup(props, context)) }
    const app = frameOf(screen, () => h(watched, { box, page: { width: 600, fromRight } }))
    app.mount(new Part(1, 'div'))
    const { left, top, width } = got.place.value
    app.unmount()
    return [left, top, width].join(' ')
  }
  assert.equal(placeOf({ left: 20, right: 60, top: 100, bottom: 300 }), '20px 100px 160px')
  assert.equal(placeOf({ left: 20, right: 580, top: 100, bottom: 140 }), '20px 104px 320px', 'in the middle of what is low')
  assert.equal(placeOf({ left: 540, right: 600, top: 0, bottom: 200 }), '440px 0px 160px')
  assert.equal(placeOf({ left: 20, right: 580, top: 0, bottom: 200 }, true), '260px 0px 320px', 'read from the right')
  assert.equal(placeOf({ left: 0, right: 60, top: 0, bottom: 200 }, true), '0px 0px 160px')
  Object.assign(screen, { typing: null })
  await rest()
  canvas.close()
})

test('a button of Studio has the letters the server takes, and nothing else is cut', async () => {
  const mostOf = async (xml, name, changes = []) => {
    const canvas = await openCanvas(xml, { changes })
    canvas.screen.pick(canvas.screen.standing().find((one) => one.label === name).node)
    await rest()
    await canvas.press('F2')
    const { maxlength } = canvas.input().props
    await key(canvas, 'Escape')
    canvas.close()
    return maxlength
  }
  const added = { do: 'add', what: { tag: 'button', name: 'studio_go', nth: 1, added: true }, new: { tag: 'button', name: 'studio_go', does: 'open' }, where: 'inside', at: { tag: 'header', nth: 1 } }
  const words = { do: 'set', what: added.what, attribute: 'string', value: 'Mine' }
  const bar = '<form><header><button name="go" type="object" string="Confirm"/></header></form>'
  assert.deepEqual([await mostOf(bar, 'Confirm'), await mostOf(PLAIN, 'E-mail')], [null, null])
  assert.equal(await mostOf(bar, 'Mine', [added, words].map(({ what, ...one }) => ({ ...one, what: { tag: what.tag, name: what.name, nth: 1 } }))), 60)
})

// ---- the bar and the menu ----

test('the bar has what can be done with a thing, and the whole screen has none', async () => {
  const canvas = await openCanvas(`<form><header><button name="go" type="object" string="Confirm"/></header><sheet><group name="g" string="Who"><field name="email"/></group><notebook><page name="one" string="First"><field name="reason"/></page></notebook></sheet></form>`)
  const actsOn = async (words) => {
    await canvas.clickOn(words)
    return canvas.acts()
  }
  assert.deepEqual([await actsOn('Confirm'), await actsOn('Who'), await actsOn('E-mail'), await actsOn('First')], Array.from({ length: 4 }, () => ['Rename', 'Hide']))
  canvas.screen.pick(canvas.screen.arch)
  await rest()
  assert.equal(canvas.bar(), null)
  canvas.screen.pick(canvas.screen.arch.children[1].children[1])
  await rest()
  assert.deepEqual(canvas.acts(), ['Hide'], 'the tabs together have no label')
  canvas.screen.looking = true
  await rest()
  assert.equal(canvas.bar(), null)
  canvas.close()
})

test('the menu is at the pointer, by its key or under the bar, and has the steps to both sides', async () => {
  const canvas = await openCanvas(PLAIN)
  const words = () => canvas.menu()?.map((one) => one.words.replace(/\s+/gu, ' ').trim())
  let isTaken = false
  const callAt = async (place, more = {}) => {
    isTaken = false
    canvas.glass().props.onContextmenu(canvas.eventAt(...place, { button: 2, preventDefault: () => (isTaken = true), ...more }))
    await rest()
  }
  await callAt([5, 1000])
  assert.deepEqual([isTaken, words()], [false, undefined], 'nothing is there, so the menu is the browser\'s')
  await callAt(canvas.middleOf('E-mail'))
  assert.deepEqual([isTaken, canvas.picked()], [true, 'E-mail'])
  assert.deepEqual(words(), ['Rename F2', 'Hide Delete', 'Up', 'Down', 'More in the panel'])
  const choose = async (label) => {
    canvas.menu().find((one) => one.words.includes(label)).props.onClick()
    await rest()
  }
  await choose('Down')
  assert.deepEqual([canvas.changed(), canvas.menu(), canvas.words().includes('Number Reason E-mail')], [['move email'], null, true])
  // The menu key, and nothing while a button of the panel has the keys.
  const byKey = async (more = {}) => {
    heard.get('contextmenu').forEach((one) => one({ button: -1, defaultPrevented: false, preventDefault() {}, ...more }))
    await rest()
  }
  globalThis.document.activeElement = new Part(1, 'button')
  await byKey()
  assert.equal(canvas.menu(), null)
  globalThis.document.activeElement = globalThis.document.body
  await byKey({ button: 2 })
  await byKey({ defaultPrevented: true })
  assert.equal(canvas.menu(), null, 'a press elsewhere has the browser\'s menu, and one that was answered no second one')
  await byKey()
  assert.deepEqual([words(), canvas.menu().map((one) => one.props['aria-disabled'])], [['Rename F2', 'Hide Delete', 'Up', 'Down', 'Put it back', 'More in the panel'], [false, false, false, true, false, false]], 'it is the last one now')
  await choose('Put it back')
  assert.deepEqual(canvas.changed(), [])
  canvas.bar().children.findLast((one) => one.tag === 'button').props.onClick({ currentTarget: canvas.bar() })
  await rest()
  Object.assign(canvas.screen, { tab: 'whole' })
  await choose('More in the panel')
  assert.deepEqual([canvas.screen.tab, canvas.screen.panelAsked], ['edit', 1])
  canvas.close()
})

test('the menu of the bar begins where the bar does, from where one begins to read, and a press on the bar is no press on the page', async () => {
  const placeOf = async (readFrom) => {
    globalThis.readFrom = readFrom
    const canvas = await openCanvas(PLAIN)
    await canvas.clickOn('E-mail')
    canvas.bar().children.findLast((one) => one.tag === 'button').props.onClick({ currentTarget: canvas.bar() })
    await rest()
    const { left } = globalThis.document.body.querySelector('.st-thing-menu').props.style
    let isStopped = false
    canvas.bar().props.onClick({ stopPropagation: () => (isStopped = true) })
    assert.ok(isStopped)
    canvas.close()
    return left
  }
  assert.deepEqual([await placeOf('ltr'), await placeOf('rtl')], ['8px', `${WIDE - 180}px`])
})

test('what stands beside each other goes to the left and to the right', async () => {
  const canvas = await openCanvas(lines(THREE))
  await canvas.clickOn('Text')
  canvas.bar().children.findLast((one) => one.tag === 'button').props.onClick({ currentTarget: canvas.bar() })
  await rest()
  const steps = canvas.menu().slice(2, 4)
  assert.deepEqual(steps.map((one) => [one.words.trim(), one.props['aria-disabled']]), [['To the left', true], ['To the right', false]])
  steps[1].props.onClick()
  await rest()
  assert.deepEqual(page.querySelectorAll('th').map((one) => one.words.trim()), ['Amount', 'Text', 'Price'])
  canvas.close()
})

test('on a screen that is read from the right a step goes where its words and its arrow say', async () => {
  const { stepsOfPicked } = await editorPart('screens/pointing.js')
  await inTurn([['ltr', 'after', 'on'], ['rtl', 'before', 'on']], async ([readFrom, where, icon]) => {
    globalThis.readFrom = readFrom
    const canvas = await openCanvas(lines(THREE))
    await canvas.clickOn('Amount')
    const { left } = page.querySelectorAll('th')[1].getBoundingClientRect()
    const step = stepsOfPicked(canvas.screen).find((one) => one.label === 'To the right')
    assert.deepEqual([step.key, step.icon, step.off], [where, icon, false], readFrom)
    canvas.bar().children.findLast((one) => one.tag === 'button').props.onClick({ currentTarget: canvas.bar() })
    await rest()
    canvas.menu().find((one) => one.words.trim() === 'To the right').props.onClick()
    await rest()
    const now = page.querySelectorAll('th').find((one) => one.words.trim() === 'Amount').getBoundingClientRect()
    assert.equal(now.left, left + COLUMN, readFrom)
    canvas.close()
  })
})

test('a step goes past what is not drawn, so that each press shows something and is one step to undo', async () => {
  const canvas = await openCanvas('<form><group name="g"><field name="name"/><field name="email" invisible="1"/><field name="state" invisible="name"/><field name="reason"/></group></form>')
  const { stepsOfPicked } = await editorPart('screens/pointing.js')
  await canvas.clickOn('Reason')
  const [up, down] = stepsOfPicked(canvas.screen)
  assert.deepEqual([up.off, down.off], [false, true])
  up.run()
  await rest()
  assert.match(canvas.words(), /Reason.*Number/u)
  assert.deepEqual([canvas.changed(), canvas.screen.draft.done.length], [['move reason'], 1])
  assert.deepEqual(stepsOfPicked(canvas.screen).map((one) => one.off), [true, false])
  canvas.screen.draft.undo()
  await rest()
  assert.match(canvas.words(), /Number.*Reason/u)
  canvas.close()
  assert.equal(canvas.screen.onCanvas, null)
})

test('on a board a field that is empty on the card that is measured is a neighbour, with no card too, and one that is hidden is not', async () => {
  const { besidePicked } = await editorPart('screens/pointing.js')
  const xml = '<kanban><card><field name="name"/><field name="email"/><field name="state" invisible="1"/><field name="reason"/></card></kanban>'
  await inTurn([{ ...ORDER, email: '' }, null], async (order) => {
    const canvas = await openCanvas(xml, { kind: 'kanban', order })
    canvas.screen.pick(canvas.screen.arch.children.find((one) => one.tag === 'card').children.at(-1))
    await rest()
    const stepUp = () => besidePicked(canvas.screen).before?.attrs.name
    assert.equal(stepUp(), 'email')
    canvas.screen.pick(canvas.screen.arch.children.find((one) => one.tag === 'card').children[1])
    await rest()
    assert.deepEqual([stepUp(), besidePicked(canvas.screen).after.attrs.name], ['name', 'reason'])
    canvas.close()
  })
})

test('what is not drawn itself, nor anything beside it, can still take a step', async () => {
  const { stepsOfPicked } = await editorPart('screens/pointing.js')
  const canvas = await openCanvas('<form><field name="reason"/><group name="g" invisible="1"><field name="name"/><field name="email"/></group></form>')
  canvas.screen.pick(canvas.screen.arch.children[1].children[1])
  await rest()
  assert.deepEqual(stepsOfPicked(canvas.screen).map((one) => one.off), [false, true])
  canvas.close()
})

test('on a search a step stays in the list the thing stands in', async () => {
  const { besidePicked } = await editorPart('screens/pointing.js')
  const canvas = await openCanvas('<search><field name="name"/><filter name="mine" string="Mine" domain="[]"/><filter name="late" string="Late" domain="[]"/><filter name="by_state" string="Status" context="{\'group_by\': \'state\'}"/></search>', { kind: 'search' })
  const [field, mine, late, group] = canvas.screen.arch.children
  const around = [field, mine, late, group].map((node) => {
    canvas.screen.pick(node)
    const { before, after } = besidePicked(canvas.screen)
    return [before, after].map((one) => one && one.attrs.name)
  })
  assert.deepEqual(around, [[null, null], [null, 'late'], ['mine', null], [null, null]])
  canvas.close()
})

test('who comes back from another side finds the tab of what is picked open, and its steps in the panel', async () => {
  const { stepsOfPicked } = await editorPart('screens/pointing.js')
  const steps = []
  const canvas = await openCanvas(FILLED, { beside: (screen) => h(() => {
    steps.push(screen.picked ? stepsOfPicked(screen).map((one) => one.off) : [])
    return null
  }) })
  const [, second] = canvas.screen.arch.children.at(-1).children
  await inTurn([second, second.children[1]], async (node) => {
    canvas.screen.pick(node)
    await rest()
    await canvas.goAndReturn()
    assert.deepEqual([page.querySelector('.tab.on').words, steps.at(-1)], ['Second', [false, true]])
  })
  canvas.close()
})

// What the bar takes of the page: its place and how large it is.
const barBox = (canvas) => {
  const bar = canvas.bar()
  const { left, top } = Object.assign({}, ...[bar.props.style].flat())
  return { left: Number.parseFloat(left), top: Number.parseFloat(top), right: Number.parseFloat(left) + bar.offsetWidth, bottom: Number.parseFloat(top) + bar.offsetHeight }
}
test('the bar takes no press that is meant for a neighbour of what is picked, whichever way one reads', async () => {
  await inTurn(['ltr', 'rtl'], async (readFrom) => {
    globalThis.readFrom = readFrom
    const canvas = await openCanvas(PLAIN)
    await inTurn(['Number', 'E-mail', 'Reason'], async (picked) => {
      await canvas.clickOn(picked)
      const bar = barBox(canvas)
      const from = page.querySelector('.st-screen').getBoundingClientRect().top
      const labels = page.querySelectorAll('.f-label')
      const values = page.querySelectorAll('.f-value')
      labels.forEach((label, nth) => {
        const [{ top }, { bottom }] = [label, values[nth]].map((one) => one.getBoundingClientRect())
        const isFree = bar.bottom <= top - from || bar.top >= bottom - from
        assert.ok(isFree || label.words.trim() === picked, `${readFrom}: the bar of ${picked} lies on ${label.words}`)
      })
    })
    canvas.close()
  })
})

test('a step goes to what is really beside a thing, and only where its place is Studio\'s to say', async () => {
  const { besidePicked } = await editorPart('screens/pointing.js')
  const stepsFrom = async (xml, pick, more) => {
    const canvas = await openCanvas(xml, more)
    await canvas.clickOn(pick)
    const { before, after } = besidePicked(canvas.screen)
    canvas.close()
    return [before, after].map((one) => one && one.attrs.name)
  }
  assert.deepEqual(await stepsFrom(lines('<field name="name"/><button name="go" string="Go"/><field name="amount"/>'), 'Text'), [null, 'amount'], 'in a table to the next column')
  assert.deepEqual(await stepsFrom('<form><group name="g"><widget name="app_map"/><field name="email"/><field name="name"/></group></form>', 'E-mail'), [null, 'name'], 'past nothing that has no name for the server')
  const later = (arch) => [{ app: 'sale', name: 'sale.view', roles: {}, arch: arch.replace('<field name="name"></field><field name="email"></field>', '<field name="email"></field><field name="name"></field>') }]
  assert.deepEqual(await stepsFrom(PLAIN, 'E-mail'), ['name', 'reason'])
  assert.deepEqual(await stepsFrom(PLAIN, 'E-mail', { later }), [null, null], 'an app puts it elsewhere afterwards')
})

// ---- hidden, and back again ----

test('Delete hides what is picked, says so, and one press brings it back whatever was done since', async () => {
  const canvas = await openCanvas(PLAIN)
  await canvas.clickOn('E-mail')
  canvas.bar().querySelectorAll('button').find((one) => one.props.title === 'Hide').props.onClick()
  await rest()
  assert.deepEqual([canvas.changed(), state.message.text, state.message.kind], [['set email invisible 1'], 'Hidden', 'ok'])
  assert.deepEqual([canvas.words().includes('E-mail'), canvas.bar()], [false, null])
  await canvas.clickOn('Number')
  await canvas.press('F2')
  type(canvas, 'No.')
  await key(canvas, 'Enter')
  answer('undo')
  await rest()
  assert.deepEqual([canvas.changed(), canvas.picked()], [['set name string No.'], 'E-mail'])
  canvas.close()
})

test('a condition of Studio goes with what is hidden, and comes back with it', async () => {
  const { hideHere } = await editorPart('screens/pointing.js')
  const canvas = await openCanvas(PLAIN, { changes: [ONLY_DONE] })
  await canvas.clickOn('Reason')
  assert.equal(hideHere(canvas.screen), true)
  await rest()
  assert.deepEqual(canvas.changed(), ['set reason invisible 1'])
  answer('undo')
  await rest()
  assert.deepEqual(canvas.screen.draft.content, [ONLY_DONE])
  canvas.close()
})

test('what Studio put there goes off whole, and nothing is said where nothing is hidden', async () => {
  const { hideHere } = await editorPart('screens/pointing.js')
  const added = { do: 'add', new: { tag: 'field', name: 'reason' }, where: 'after', at: { tag: 'field', name: 'name', nth: 1 }, what: { tag: 'field', name: 'reason', nth: 1 } }
  const canvas = await openCanvas('<form><group name="g"><field name="name"/></group></form>', { changes: [added] })
  assert.deepEqual([hideHere(canvas.screen), state.message], [false, null], 'nothing is picked')
  canvas.screen.pick(canvas.screen.arch)
  assert.deepEqual([hideHere(canvas.screen), state.message], [false, null], 'the whole form stays')
  await canvas.clickOn('Reason')
  assert.deepEqual(canvas.acts(), ['Rename', 'Take it off'])
  canvas.bar().children.findLast((one) => one.tag === 'button').props.onClick({ currentTarget: canvas.bar() })
  await rest()
  assert.deepEqual(canvas.menu().map((one) => one.words.trim().split(' ')[0]), ['Rename', 'Take', 'Up', 'Down', 'More'], 'there is nothing to put it back to')
  hideHere(canvas.screen)
  await rest()
  assert.deepEqual([canvas.changed(), state.message.text], [[], 'Taken off'])
  answer('undo')
  await rest()
  assert.deepEqual([canvas.changed(), canvas.picked()], [['add reason'], 'Reason'])
  hideHere(canvas.screen)
  await rest()
  canvas.screen.draft.thing = 99
  answer('undo')
  await rest()
  assert.deepEqual(canvas.changed(), [], 'another screen is open by then')
  canvas.close()
})

test('what an app decides after Studio is neither hidden nor renamed, and it is said why', async () => {
  const later = (arch) => [{ app: 'sale', name: 'sale.view', roles: {}, arch: arch.replace('<field name="email">', '<field name="email" string="Post" invisible="0">') }]
  const canvas = await openCanvas(PLAIN, { later })
  await canvas.clickOn('Post')
  assert.deepEqual(canvas.acts(), ['Rename', 'Hide'])
  const said = await inTurn(canvas.bar().querySelectorAll('button').slice(1, 3), async (button) => {
    state.message = null
    button.props.onClick()
    await rest()
    return state.message.text
  })
  said.forEach((words) => assert.match(words, /decides this after Studio/u))
  assert.deepEqual([canvas.input(), canvas.changed()], [null, []])
  canvas.close()
})

test('a part of a search is taken off, and a card has no labels to change', async () => {
  const search = await openCanvas('<search><field name="name"/><filter name="mine" string="My orders" domain="[]"/></search>', { kind: 'search' })
  await search.clickOn('My orders')
  assert.deepEqual(search.acts(), ['Rename', 'Take it off'])
  search.bar().querySelectorAll('button').find((one) => one.props.title === 'Take it off').props.onClick()
  await rest()
  assert.deepEqual([search.changed(), state.message.text], [['remove mine'], 'Taken off'])
  search.close()
  const board = await openCanvas('<kanban><field name="email"/><card><field name="name"/></card></kanban>', { kind: 'kanban' })
  await board.clickOn('S00007')
  assert.deepEqual([board.picked(), board.acts()], ['Number', ['Hide']])
  await board.clickOn('S00007')
  assert.equal(board.input(), null)
  board.close()
})

test('a printed document has no bar and no menu, and a second click only picks', async () => {
  const { usePointing } = await editorPart('screens/pointing.js')
  const canvas = await openCanvas(PLAIN)
  const { screen } = canvas
  canvas.close()
  screen.kind = 'document'
  const [email] = screen.arch.children[0].children[0].children.slice(1)
  const paper = { value: { getBoundingClientRect: () => ({ left: 0, top: 0 }), closest: () => null } }
  const { warn } = console
  console.warn = () => {} // it is on no page
  const pointing = usePointing(screen, { paper, drawings: (add) => add(email, { left: 0, top: 0, right: 100, bottom: 30 }) })
  console.warn = warn
  globalThis.document.activeElement = new Part(1, 'input')
  await inTurn([1, 2], async () => {
    pointing.press(canvas.eventAt(5, 5))
    pointing.tap(canvas.eventAt(5, 5))
  })
  let isTaken = false
  pointing.callMenu(canvas.eventAt(5, 5, { preventDefault: () => (isTaken = true) }))
  assert.deepEqual([screen.picked.name, screen.typing, pointing.menu, isTaken, globalThis.document.activeElement.tag], ['email', null, null, false, 'input'])
})
