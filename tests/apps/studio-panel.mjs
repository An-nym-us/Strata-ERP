// The panel beside a screen that is arranged in Studio, without a browser, for its tests: the side for screens with its real files, a
// server that keeps nothing and draws what is asked for as the editor's own files have it, and one part of the panel drawn with its real
// template on a page of plain nodes. Each test begins with beginPanel(): beforeEach(beginPanel)
import assert from 'node:assert/strict'
import { h } from 'vue'

import { createApp, textOf } from '../../client/tests/drawing.js'
import { passTurns } from '../../client/tests/waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem() {} } })
const nobodyListens = { addEventListener() {}, removeEventListener() {} }
const noBrowser = {
  Node: { ELEMENT_NODE: 1 },
  ...Object.fromEntries(['Document', 'ShadowRoot'].map((name) => [name, function NotHere() {}])), // a box asks whether the page has the keys
  window: { location: { hash: '' }, ...nobodyListens },
  location: { hash: '#/screens/47' },
  matchMedia: () => ({ matches: false, ...nobodyListens }),
  getComputedStyle: () => ({ direction: 'ltr' }),
  ...nobodyListens,
}
Object.assign(globalThis, noBrowser)

export const editorPart = (name) => import(new URL(`../../apps/studio/editor/src/${name}`, import.meta.url).href)
const { giveSide } = await editorPart('kit/own-side.js')
const { side } = await editorPart('screens/side.js')
const { asHomes, drawnFrom } = await editorPart('screens/homes.js')
const { default: WhenRules } = await editorPart('screens/WhenRules.vue')
const { api, session } = await import('@client/server/api.js')
const { debugMode } = await import('@client/debug/debug-mode.js')
const { forgetFields } = await import('@client/shared/exchange.js')
const { focus } = await import('@client/shared/focus.js')
const { state, viewsChanged } = await import('@client/shared/store.js')
const { t } = await import('@client/shared/texts.js')
const { parseXml } = await import('@client/views/xml.js')

// A window over the page needs a browser: here it stands where it is asked for.
WhenRules.components.DialogBox = {
  name: 'WindowOfTest',
  props: { title: String, wide: Boolean },
  emits: ['close'],

  setup(props, { expose, slots }) {
    expose({})
    return () => h('section', { class: 'window' }, [h('h2', props.title), slots.default(), h('footer', slots.foot())])
  },
}

const STATES = [{ value: 'draft', label: 'Quotation' }, { value: 'sale', label: 'Order' }, { value: 'cancel', label: 'Cancelled' }]
// Of each model name -> field; what each field is called stands first.
const named = (...all) => all.map(([name, label, type = 'char', more = {}]) => ({ name, label, type, searchable: true, sortable: true, ...more }))
export const FIELDS = {
  order: named(['name', 'Number'], ['reason', 'Reason'], ['kind', 'Kind', 'selection', { selection: [{ value: 'a', label: 'A' }] }], ['state', 'Status', 'selection', { selection: STATES }], ['partner_id', 'Customer', 'many2one', { model: 'partner' }], ['paid', 'Paid', 'boolean'], ['total', 'Total', 'float'], ['due', 'Due', 'datetime'], ['must', 'Company', 'char', { required: true }], ['made', 'Made', 'char', { readonly: true }], ['line_ids', 'Lines', 'one2many', { model: 'line', inverse: 'order_id' }], ['part_ids', 'Parts', 'one2many', { model: 'part', inverse: 'order_id' }], ['page_ids', 'Pages', 'one2many', { model: 'page', inverse: 'order_id' }], ['stamp_ids', 'Stamps', 'one2many', { model: 'stamp', inverse: 'order_id' }], ['blank_ids', 'Blanks', 'one2many', { model: 'blank', inverse: 'order_id' }], ['tag_ids', 'Tags', 'many2many', { model: 'tag' }], ['file_ids', 'Files', 'one2many', { model: 'ir.attachment', file: 'files' }]),
  line: named(['id', 'ID', 'integer'], ['order_id', 'Order', 'many2one', { model: 'order' }], ['name', 'Description'], ['product', 'Product'], ['amount', 'Amount', 'float'], ['price', 'Price', 'float'], ['state', 'Line status', 'selection', { selection: STATES }], ['note', 'Note', 'text'], ['tax_ids', 'Taxes', 'many2many', { model: 'tax' }], ['sequence', 'Sequence', 'integer'], ['picture', 'Picture', 'image', { file: 'image' }], ['create_date', 'Created on', 'datetime'], ['company_id', 'Company', 'many2one', { model: 'res.company' }]),
  tag: named(['name', 'Tag'], ['done', 'Done', 'boolean']),
  part: named(['order_id', 'Order', 'many2one', { model: 'order' }], ['name', 'Part']),
  page: named(['create_date', 'Created on', 'datetime'], ['name', 'Text']),
  stamp: named(['create_date', 'Created on', 'datetime']),
  blank: named(['order_id', 'Order', 'many2one', { model: 'order' }]),
}
const xmlOf = (node) => (node.tag ? `<${node.tag}${Object.entries(node.attrs).map(([name, value]) => ` ${name}="${value.replace(/&/gu, '&amp;').replace(/"/gu, '&quot;').replace(/</gu, '&lt;')}"`).join('')}>${node.children.map(xmlOf).join('')}</${node.tag}>` : node.text)

export function beginPanel() {
  Object.assign(globalThis, noBrowser)
  Object.assign(debugMode, { on: false })
  Object.assign(state, { menus: [], message: null, names: { partner: { 3: 'Ada' } } })
  session.user = { uid: 2 }
  globalThis.document = { documentElement: { dataset: {} }, body: {}, activeElement: null, createElement: () => ({}), querySelector: () => null }
}

const KINDS = { form: 47, list: 48, kanban: 49, search: 50, calendar: 51, gantt: 52, graph: 53, pivot: 54 } // the client keeps what an action says
// Opens a screen of orders the app ships as `xml`. `later`: the views that come after Studio's, given the screen with its changes;
// `needs`: who needs what changes take away, given them; `refuses`: whether the server does not take these changes; `choices`: what else
// it says of the buttons there can be (button_choices); `rights`: gives what it says of who may do what (who_may); `order`: what
// the records of every model are sorted by.
export async function openPanel(xml, { kind = 'form', later = () => [], needs = () => [], refuses = () => false, choices = {}, rights = () => null, order = '' } = {}) {
  forgetFields()
  viewsChanged()
  const shipped = parseXml(xml)
  api.describe = async () => ({ order })
  api.action = async () => ({ id: KINDS[kind], name: 'Orders', res_model: 'order', view_mode: ['form', 'search'].includes(kind) ? [] : [kind], views: [], search_view_id: 3, domain: [], context: {} })
  api.model = async (model) => {
    const views = { form: { id: 5, arch: '<form/>' }, search: { id: 3, arch: '<search/>' }, [kind]: { id: 6, arch: xml } }
    return { fields: FIELDS[model] || [], may: {}, views, records: [], values: {}, result: [] }
  }
  const drawn = (wanted) => xmlOf(drawnFrom(shipped, asHomes(shipped, JSON.parse(wanted))))
  const answers = {
    printed_documents: () => '[]',
    roles: () => '[]',
    screens_to_open: () => '[]',
    button_choices: () => JSON.stringify({ documents: [], texts: [], letters: 'mail', ...choices }),
    look([, wanted]) {
      if (refuses(JSON.parse(wanted))) {
        throw new Error('refused')
      }
      return drawn(wanted)
    },
    after: ([, wanted]) => JSON.stringify({ roles: {}, views: later(drawn(wanted)) }),
    needed_by: ([, wanted]) => JSON.stringify(needs(JSON.parse(wanted))),
    who_may: () => JSON.stringify(rights()),
    work_on: () => JSON.stringify({ published: 1, content: [], draft: null, history: [], state: '', unsure: '' }),
    keep_draft: () => 'mark',
  }
  api.call = async (_model, _ids, method, args) => answers[method](args)
  const screen = side()
  await screen.open(kind === 'form' ? `${KINDS.form}` : `${KINDS[kind]}.${kind}`)
  return screen
}

const all = (node) => [node, ...(node.children || []).flatMap(all)]
const wordsOf = (node) => textOf(node).replace(/\s+/gu, ' ').trim()
// Draws `part` of the panel for this side. What Vue says while it draws fails the test, once it is closed.
export async function drawPanel(part, screen) {
  const page = { getRootNode: () => page }
  const said = []
  const app = createApp({
    name: 'FrameOfTest',

    setup(_props, { expose }) {
      expose({})
      giveSide(() => screen)
      return () => h(part)
    },
  })
  Object.assign(app.config, { warnHandler: (words) => said.push(words) })
  app.config.globalProperties.t = t
  app.directive('focus', focus)
  app.mount(page)
  const rest = () => passTurns(20)
  await rest()
  const found = (tag, words = '') => all(page).filter((node) => node.tag === tag && [wordsOf(node), node.given?.title, node.given?.['aria-label']].includes(words || wordsOf(node)))
  const one = (tag, words) => {
    const [first, ...more] = found(tag, words)
    assert.ok(first && !more.length, `${first ? more.length + 1 : 0} times <${tag}> "${words}" in: ${wordsOf(page)}`)
    return first
  }
  const does = async (work) => {
    work()
    await rest()
  }
  return {
    page,
    found,
    one,
    rest,
    does,
    words: () => wordsOf(page),
    said: wordsOf,
    press: (words) => does(() => one('button', words).given.onClick({})),
    // Chooses in a list, or types in a box, that goes by this label; the last one, where a window has several.
    set: (label, value) =>
      does(() => {
        const { given } = all(page).findLast((node) => ['select', 'input'].includes(node.tag) && node.given?.['aria-label'] === label)
        return given['onUpdate:modelValue'] ? given['onUpdate:modelValue'](value) : given.onChange({ target: { value } })
      }),
    // Ticks the choice with these words, or takes the tick away.
    tick: (words, checked = true) => does(() => all(one('label', words)).find((node) => node.tag === 'input').given.onChange({ target: { checked } })),
    // The part of the panel with this label or class, to look in.
    within(name) {
      const holder = all(page).find((node) => ['st-when', 'st-row', 'st-switch', 'st-column'].some((kind) => String(node.given?.class || '').split(' ').includes(kind)) && wordsOf(node).startsWith(name))
      assert.ok(holder, `${name} in: ${wordsOf(page)}`)
      const buttons = all(holder).filter((node) => node.tag === 'button')
      return {
        words: wordsOf(holder),
        on: buttons.filter((node) => node.given['aria-pressed']).map(wordsOf),
        press: (words) => does(() => buttons.find((node) => [wordsOf(node), node.given.title].includes(words)).given.onClick({})),
        turn: (on) => does(() => all(holder).find((node) => node.tag === 'input').given.onChange({ target: { checked: on } })),
        isOn: () => all(holder).find((node) => node.tag === 'input').given.checked,
      }
    },
    close() {
      app.unmount()
      assert.deepEqual(said, [])
    },
  }
}
// What was changed so far, as the draft holds it.
export const contentOf = (screen) => JSON.parse(JSON.stringify(screen.draft.content))
