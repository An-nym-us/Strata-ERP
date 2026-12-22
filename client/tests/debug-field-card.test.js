// Unit tests of debug mode's field card: the flag the address turns on and off for the tab, where
// the card goes beside its label, the facts each kind of field tells, and that hover and focus
// open nothing while debug mode is off.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { nextTick } from 'vue'
import { loadComponent, moduleOf } from './component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { debugMode, debugFromAddress, applyDebugAddress, followDebugAddress } = await import('../src/debug/debug-mode.js')
const { placeFieldCard } = await import('../src/debug/field-card.js')
const { fieldFacts } = await import('../src/debug/field-facts.js')

const cardFile = new URL('../src/debug/FieldCard.vue', import.meta.url)
const factsFile = new URL('../src/debug/FieldFacts.vue', import.meta.url)

const factsStub = moduleOf("export default { name: 'FieldFacts' }")
const FieldFacts = await loadComponent(factsFile)
const FieldCard = await loadComponent(cardFile, { './FieldFacts.vue': factsStub })

// A storage that keeps its values for as long as the object lives, as sessionStorage does for a tab.
function memoryStorage() {
  const kept = new Map()
  return {
    getItem: (key) => (kept.has(key) ? kept.get(key) : null),
    setItem: (key, value) => kept.set(key, String(value)),
  }
}
function useStorage(storage) {
  Object.defineProperty(globalThis, 'sessionStorage', { configurable: true, value: storage })
}

// A window just big enough to follow the address and listen while a card is open.
function fakeWindow(search = '', hash = '') {
  const listeners = new Map()
  return {
    location: { search, hash },
    innerWidth: 1000,
    innerHeight: 800,
    addEventListener(type, handler, options) {
      listeners.set(type, [...(listeners.get(type) || []), { handler, capture: options === true }])
    },
    removeEventListener(type, handler, options) {
      listeners.set(type, (listeners.get(type) || []).filter((one) => one.handler !== handler || one.capture !== (options === true)))
    },
    count(type) {
      return (listeners.get(type) || []).length
    },
    captureOf(type) {
      return (listeners.get(type) || [])[0]?.capture ?? null
    },
    fire(type, event = {}) {
      for (const one of [...(listeners.get(type) || [])]) {
        one.handler(event)
      }
    },
  }
}

async function withWindow(window, run) {
  const had = Object.hasOwn(globalThis, 'window')
  const before = globalThis.window
  globalThis.window = window
  try {
    return await run()
  } finally {
    if (had) {
      globalThis.window = before
    } else {
      delete globalThis.window
    }
  }
}

// setup() outside a mounted component warns about onBeforeUnmount; the hooks it would register are
// not what these tests drive.
function cardWith(props) {
  const warn = console.warn
  console.warn = () => {}
  try {
    return FieldCard.setup({ tag: 'label', help: '', attrs: {}, model: '', ...props })
  } finally {
    console.warn = warn
  }
}

function rowsFor(field, attrs = {}, model = '') {
  return FieldFacts.setup({ field, attrs, model }).rows.value
}

test('the address says debug on or off before or after the hash, and other values say nothing', () => {
  assert.equal(debugFromAddress('', ''), null)
  assert.equal(debugFromAddress('?debug=1', ''), true)
  assert.equal(debugFromAddress('?debug=0', ''), false)
  assert.equal(debugFromAddress('?m=9&debug=1', ''), true)
  assert.equal(debugFromAddress('', '#/a/6?debug=1'), true)
  assert.equal(debugFromAddress('', '#/a/6?debug=0&m=2'), false)
  assert.equal(debugFromAddress('', '#/a/6'), null)
  assert.equal(debugFromAddress('?debug=assets', '#/a/6'), null)
  assert.equal(debugFromAddress('?debug=2', '#/a/6?debug=1'), true)
  assert.equal(debugFromAddress('?debug=1', '#/a/6?debug=0'), false) // the hash's query stands first
  assert.equal(debugFromAddress('?debug=1', '#/a/6?debug=assets'), true) // an unknown hash value says nothing
  assert.equal(debugFromAddress('?debug=0', '#/a/6?debug=1'), true)
})

test('a setting in the address is remembered in sessionStorage for the tab; no setting keeps it', () => {
  useStorage(memoryStorage())
  debugMode.on = false
  assert.equal(applyDebugAddress('', '#/a/6'), false)
  assert.equal(debugMode.on, false)
  assert.equal(applyDebugAddress('?debug=1', '#/a/6'), true)
  assert.equal(debugMode.on, true)
  assert.equal(sessionStorage.getItem('strata.debug'), '1')
  debugMode.on = false
  assert.equal(applyDebugAddress('', '#/a/6/12'), true) // remembered, not the flag that happened to be off
  assert.equal(applyDebugAddress('?debug=0', '#/a/6'), false)
  assert.equal(debugMode.on, false)
  assert.equal(sessionStorage.getItem('strata.debug'), '0')
  assert.equal(applyDebugAddress('', '#/a/6'), false)
  useStorage(memoryStorage())
  assert.equal(applyDebugAddress('', '#/a/6'), false) // another tab remembers nothing
  assert.equal(applyDebugAddress('', '#/a/6?debug=1'), true)
  assert.equal(sessionStorage.getItem('strata.debug'), '1')
  assert.equal(applyDebugAddress(), true) // no location outside a browser: the stored setting stands
})

test('a storage that refuses leaves the flag working for the screen', () => {
  useStorage({
    getItem() {
      throw new Error('refused')
    },
    setItem() {
      throw new Error('refused')
    },
  })
  debugMode.on = true
  assert.equal(applyDebugAddress('', ''), false)
  assert.equal(applyDebugAddress('?debug=1', ''), true)
  assert.equal(debugMode.on, true)
  assert.equal(applyDebugAddress('', ''), false)
  assert.equal(applyDebugAddress('?debug=0', ''), false)
})

test('following the address notices a query typed after the hash, and stops when told', async () => {
  useStorage(memoryStorage())
  debugMode.on = false
  assert.equal(typeof followDebugAddress(), 'function') // no window: nothing to follow
  await withWindow(fakeWindow('', '#/a/6'), async () => {
    const fake = globalThis.window
    const stop = followDebugAddress()
    assert.equal(debugMode.on, false)
    assert.equal(fake.count('hashchange'), 1)
    assert.equal(fake.count('popstate'), 1)
    fake.location.hash = '#/a/6?debug=1'
    fake.fire('hashchange')
    assert.equal(debugMode.on, true)
    assert.equal(sessionStorage.getItem('strata.debug'), '1')
    fake.location.hash = '#/a/6?debug=0'
    fake.fire('popstate')
    assert.equal(debugMode.on, false)
    stop()
    assert.equal(fake.count('hashchange'), 0)
    assert.equal(fake.count('popstate'), 0)
    fake.location.hash = '#/a/6?debug=1'
    fake.fire('hashchange')
    assert.equal(debugMode.on, false)
  })
})

test('the card goes below its trigger, then above near the bottom, and stays inside the window', () => {
  const card = { width: 300, height: 200 }
  const middle = { left: 100, top: 100, right: 180, bottom: 120, width: 80, height: 20 }
  assert.deepEqual(placeFieldCard(middle, card, { width: 1000, height: 800 }), { left: 100, top: 128 })
  const low = { left: 100, top: 700, right: 180, bottom: 720, width: 80, height: 20 }
  assert.deepEqual(placeFieldCard(low, card, { width: 1000, height: 800 }), { left: 100, top: 492 })
  const right = { left: 900, top: 100, right: 980, bottom: 120, width: 80, height: 20 }
  assert.deepEqual(placeFieldCard(right, card, { width: 1000, height: 800 }), { left: 692, top: 128 })
  const zero = { left: 0, top: 0, right: 40, bottom: 10, width: 40, height: 10 }
  assert.deepEqual(placeFieldCard(zero, card, { width: 1000, height: 800 }), { left: 8, top: 18 })
})

test('with no room above or below the card stands to a side; with none there it scrolls in its room', () => {
  const tall = { width: 200, height: 200 }
  const side = { left: 10, top: 140, right: 110, bottom: 160, width: 100, height: 20 }
  assert.deepEqual(placeFieldCard(side, tall, { width: 1000, height: 300 }), { left: 118, top: 92 })
  const leftSide = { left: 250, top: 140, right: 350, bottom: 160, width: 100, height: 20 }
  assert.deepEqual(placeFieldCard(leftSide, tall, { width: 400, height: 300 }), { left: 42, top: 92 })
  const wide = { left: 10, top: 140, right: 310, bottom: 160, width: 300, height: 20 }
  assert.deepEqual(placeFieldCard(wide, { width: 300, height: 200 }, { width: 320, height: 300 }), { left: 10, top: 168, maxHeight: 124 })
  const low = { left: 10, top: 200, right: 310, bottom: 220, width: 300, height: 20 }
  assert.deepEqual(placeFieldCard(low, { width: 300, height: 220 }, { width: 320, height: 300 }), { left: 10, top: 8, maxHeight: 184 })
  const tiny = { left: 10, top: 0, right: 310, bottom: 150, width: 300, height: 150 }
  assert.deepEqual(placeFieldCard(tiny, { width: 300, height: 200 }, { width: 320, height: 166 }), { left: 10, top: 158, maxHeight: 0 })
})

test('the facts card tells a char field, a many2one with its domain, a selection, a computed field and a conditional requirement', () => {
  assert.deepEqual(
    rowsFor({ name: 'name', type: 'char', required: false, readonly: false }, {}, 'res.partner').map((row) => [row.key, row.value]),
    [
      ['name', 'name'],
      ['model', 'res.partner'],
      ['type', 'char'],
    ],
  )
  const partner = {
    name: 'partner_id',
    type: 'many2one',
    model: 'res.partner',
    domain: "[('company_id', '=', company_id)]",
    required: true,
    readonly: false,
  }
  const linked = rowsFor(partner, { widget: 'many2one', domain: "[('customer_rank', '>', 0)]" }, 'sale.order')
  assert.deepEqual(linked.map((row) => [row.key, row.value]), [
    ['name', 'partner_id'],
    ['model', 'sale.order'],
    ['type', 'many2one'],
    ['widget', 'many2one'],
    ['link', 'res.partner'],
    ['field.domain', "[('company_id', '=', company_id)]"],
    ['required', 'Yes'],
    ['view.domain', "[('customer_rank', '>', 0)]"],
  ])
  assert.deepEqual(linked.find((row) => row.key === 'view.domain'), { key: 'view.domain', label: 'Domain', value: "[('customer_rank', '>', 0)]" })
  assert.deepEqual(linked.find((row) => row.key === 'field.domain'), { key: 'field.domain', label: 'Field domain', value: "[('company_id', '=', company_id)]" })
  const onlyField = rowsFor({ ...partner, context: "{'default_type': 'contact'}" }, {}, 'sale.order').filter((row) => row.key.includes('domain') || row.key.includes('context'))
  assert.deepEqual(onlyField, [
    { key: 'field.domain', label: 'Field domain', value: "[('company_id', '=', company_id)]" },
    { key: 'field.context', label: 'Field context', value: "{'default_type': 'contact'}" },
  ])
  const choices = rowsFor(
    { name: 'state', type: 'selection', selection: [{ value: 'draft', label: 'Draft' }, { value: 'sale', label: 'Confirmed' }] },
    {},
    'sale.order',
  )
  assert.deepEqual(choices.find((row) => row.key === 'choices'), { key: 'choices', label: 'Choices', value: 'draft: Draft, sale: Confirmed' })
  const computed = rowsFor({ name: 'total', type: 'float', computed: true, stored: true, readonly: true }, {}, 'sale.order')
  assert.deepEqual(
    computed.filter((row) => ['readonly', 'computed', 'stored'].includes(row.key)),
    [
      { key: 'readonly', label: 'Readonly', value: 'Yes' },
      { key: 'computed', label: 'Computed', value: 'Yes' },
      { key: 'stored', label: 'Stored', value: 'Yes' },
    ],
  )
  const required = rowsFor({ name: 'vat', type: 'char', required: false, readonly: false }, { required: "state == 'sale'" }, 'res.partner')
  assert.deepEqual(required.find((row) => row.key === 'view.required'), { key: 'view.required', label: 'Required in view', value: "state == 'sale'" })
  assert.equal(required.some((row) => row.key === 'required'), false)
  const helped = fieldFacts({ name: 'name', type: 'char', help: 'Printed on invoices' }, {}, 'res.partner')
  assert.deepEqual(helped.at(-1), { key: 'help', label: 'Help', value: 'Printed on invoices' })
  assert.equal(fieldFacts({ name: 'name', type: 'char', help: '' }, {}, '').some((row) => row.key === 'help'), false)
})

test('hover and focus open the card only while debug mode is on, and leave, Escape, scroll and resize close it', async () => {
  useStorage(memoryStorage())
  const fake = fakeWindow('', '#/a/6?debug=1')
  await withWindow(fake, async () => {
    debugMode.on = false
    const card = cardWith({ field: { name: 'name', type: 'char' }, help: 'What it is called' })
    await card.enterCard()
    assert.equal(card.open.value, false)
    await card.focusCard()
    assert.equal(card.open.value, false)
    assert.equal(fake.count('keydown'), 0)
    debugMode.on = true
    await card.enterCard()
    assert.equal(card.open.value, true)
    assert.equal(fake.count('keydown'), 1)
    assert.equal(fake.count('scroll'), 1)
    assert.equal(fake.count('resize'), 1)
    assert.equal(fake.captureOf('keydown'), true)
    assert.equal(fake.captureOf('scroll'), true)
    assert.equal(fake.captureOf('resize'), false)
    card.leaveCard()
    assert.equal(card.open.value, false)
    assert.equal(fake.count('keydown'), 0)
    await card.focusCard()
    assert.equal(card.open.value, true)
    let prevented = false
    let stopped = false
    card.pressKey({ key: 'a', preventDefault: () => (prevented = true), stopPropagation: () => (stopped = true) })
    assert.equal(card.open.value, true)
    assert.equal(prevented, false)
    card.pressKey({ key: 'Escape', preventDefault: () => (prevented = true), stopPropagation: () => (stopped = true) })
    assert.equal(card.open.value, false)
    assert.equal(prevented, true)
    assert.equal(stopped, true)
    await card.enterCard()
    fake.fire('keydown', { key: 'Escape', preventDefault() {}, stopPropagation() {} }) // hovered, not focused
    assert.equal(card.open.value, false)
    await card.enterCard()
    fake.fire('resize')
    assert.equal(card.open.value, false)
    await card.enterCard()
    fake.fire('scroll')
    assert.equal(card.open.value, false)
    await card.enterCard()
    assert.equal(card.open.value, true)
    debugMode.on = false
    await nextTick()
    assert.equal(card.open.value, false)
    card.blurCard()
    assert.equal(card.open.value, false)
  })
})

test('an open card is measured and placed beside its trigger, and keeps its slot for the next showing', async () => {
  useStorage(memoryStorage())
  debugMode.on = true
  const fake = fakeWindow('', '#/a/6?debug=1')
  fake.innerWidth = 800
  fake.innerHeight = 600
  await withWindow(fake, async () => {
    const card = cardWith({ field: { name: 'name', type: 'char' } })
    card.trigger.value = { getBoundingClientRect: () => ({ left: 100, top: 500, right: 200, bottom: 520, width: 100, height: 20 }) }
    card.card.value = { offsetWidth: 300, offsetHeight: 200 }
    await card.enterCard()
    assert.deepEqual(card.place.value, { left: 100, top: 292 })
    card.leaveCard()
    card.trigger.value = { getBoundingClientRect: () => ({ left: 500, top: 100, right: 600, bottom: 120, width: 100, height: 20 }) }
    card.card.value = { offsetWidth: 200, offsetHeight: 100 }
    await card.enterCard()
    assert.deepEqual(card.place.value, { left: 500, top: 128 })
  })
})

test('the card draws the facts as text, listens to the mouse and focus, and uses only colour variables', () => {
  const source = readFileSync(cardFile, 'utf8')
  const colours = readFileSync(new URL('../src/styles/colours.css', import.meta.url), 'utf8')
  const tokens = new Set([...colours.matchAll(/--[\w-]+(?=\s*:)/g)].map((found) => found[0]))
  assert.doesNotMatch(source, /\bv-html\b|\binnerHTML\b|\bfetch\s*\(|\bapi\.|\bstore\./)
  assert.match(source, /<component :is="tag"/)
  assert.match(source, /<Teleport to="body">/)
  assert.match(source, /v-if="open && debugMode\.on"/)
  assert.match(source, /class="field-card" role="tooltip"/)
  assert.match(source, /<field-facts :field="field" :attrs="attrs" :model="model"><\/field-facts>/)
  assert.match(source, /@mouseenter="enterCard" @mouseleave="leaveCard" @focusin="focusCard" @focusout="blurCard"/)
  assert.match(source, /:aria-describedby="open && debugMode\.on \? id : null"/)
  assert.match(source, /:tabindex="debugMode\.on \? 0 : null"/)
  assert.match(source, /:title="debugMode\.on \? null : help \|\| null"/)
  assert.doesNotMatch(source, /\banimation\s*:|\btransition\s*:/) // FieldFacts carries the only motion
  const style = source.slice(source.indexOf('<style>'))
  const used = [...style.matchAll(/var\((--[\w-]+)\)/g)].map((found) => found[1])
  assert.ok(used.length > 0)
  assert.deepEqual(used.filter((token) => !tokens.has(token)), [])
  assert.doesNotMatch(style, /#[0-9a-fA-F]{3,8}\b|\b(?:rgb|rgba|hsl|hsla)\(/)
  const importsOf = (text) => [...text.matchAll(/^import .* from '([^']+)'$/gm)].map((found) => found[1])
  assert.deepEqual(importsOf(source), ['vue', './debug-mode.js', './field-card.js', './FieldFacts.vue'])
})

test('form labels and list column headers use the card, and the client follows the address', () => {
  const read = (path) => readFileSync(new URL(path, import.meta.url), 'utf8')
  const formNode = read('../src/forms/FormNode.vue')
  assert.equal((formNode.match(/<field-card\b/g) || []).length, 2)
  assert.match(formNode, /<field-card tag="label" class="f-label" :class="\{ required \}" :field="field" :attrs="attrs" :model="form\.model" :help="field\.help \|\| ''">/)
  assert.match(formNode, /<field-card v-else-if="node\.tag === 'label' && labelTarget\.field" tag="label"[^>]*:field="labelTarget\.field" :attrs="labelTarget\.attrs" :model="form\.model"/)
  assert.doesNotMatch(formNode, /<label class="f-label" :class="\{ required \}"/)
  const list = read('../src/lists/ListView.vue')
  assert.match(list, /<field-card v-for="column in shownColumns"[^>]*tag="th"[^>]*:field="column\.field" :attrs="column\.node\.attrs" :model="action\.res_model" @click="sortBy\(column\)"/)
  assert.doesNotMatch(list, /<th v-for="column in shownColumns"/)
  const lines = read('../src/fields/X2manyList.vue')
  assert.match(lines, /<field-card v-for="column in state\.columns"[^>]*tag="th"[^>]*:field="column\.field" :attrs="column\.node\.attrs" :model="field\.model"/)
  assert.doesNotMatch(lines, /<th v-for="column in state\.columns"/)
  assert.match(read('../src/forms/FormView.vue'), /const form = reactive\(\{[\s\S]*?\barch,/)
  const main = read('../src/main.js')
  assert.match(main, /import FieldCard from '\.\/debug\/FieldCard\.vue'/)
  assert.match(main, /import \{ applyDebugAddress, followDebugAddress \} from '\.\/debug\/debug-mode\.js'/)
  assert.match(main, /app\.component\('FieldCard', FieldCard\)/)
  assert.match(main, /followDebugAddress\(\)/)
  assert.match(main, /router\.afterEach\(\(\) => applyDebugAddress\(\)\)/)
  for (const file of ['../src/debug/FieldCard.vue', '../src/debug/debug-mode.js', '../src/debug/field-card.js']) {
    assert.doesNotMatch(read(file), /\bfetch\s*\(|\bapi\.|\bstore\.|XMLHttpRequest/, `${file} asks nothing of the server`)
  }
})
