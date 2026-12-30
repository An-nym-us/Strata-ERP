// Unit tests of the search field's keys (SearchBox.vue): the lines under what is typed, a link's records, the chips, and the
// conditions of a chip opened to be changed.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { reactive, ref } from 'vue'
import { createApp } from './drawing.js'
import { loadComponent, moduleOf } from './component.js'
import { nextTurn } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.window = { matchMedia: () => ({ matches: false, addEventListener() {} }), addEventListener() {}, removeEventListener() {}, location: { hash: '' } }

const { offersOf } = await import('../src/search/offers.js')
const { parseXml } = await import('../src/views/xml.js')

const asked = []
globalThis.__model = async (model, action, body) => {
  asked.push({ model, action, body })
  return { result: [[7, 'Ada'], [8, 'Adam']] }
}
const SearchBox = await loadComponent(new URL('../src/search/SearchBox.vue', import.meta.url), {
  './search.js': moduleOf('export const theSearch = () => globalThis.__search'),
  '../server/api.js': moduleOf('export const session = { lang: "en", user: {} }\nexport const api = { model: (...args) => globalThis.__model(...args) }'),
  '../shared/exchange.js': moduleOf('export const fieldsOf = async () => globalThis.__fields'),
  '../shared/store.js': moduleOf('export const attempt = (work) => work()\nexport const nameOf = (model, id) => "#" + id\nexport const notify = (text) => globalThis.__said.push(text)'),
})
const fields = { name: { name: 'name', label: 'Name', type: 'char', searchable: true, sortable: true }, partner_id: { name: 'partner_id', label: 'Customer', type: 'many2one', model: 'res.partner', searchable: true, sortable: true } }

function fieldWith({ facets = [], narrowedBy = [] } = {}) {
  globalThis.__fields = Object.values(fields)
  globalThis.__said = []
  const added = []
  const custom = []
  const held = []
  const parts = offersOf({ fields, list: parseXml('<list><field name="name"/><field name="partner_id"/></list>') }, {})
  const chips = ref(facets)
  globalThis.__search = { parts, fields, typed: reactive({ text: '', panel: false }), typing: { words: () => narrowedBy, hold: () => held.push('held') }, facets: chips, action: { res_model: 'sale.order' }, addWord: (word) => added.push(word), addCustom: (...args) => custom.push(args), reload: () => added.push('again') }
  const app = createApp({ ...SearchBox, render: () => null })
  app.mount({})
  const box = app._instance.setupState
  const focused = []
  const place = (name) => ({ focus: () => focused.push(name) })
  box.root = { querySelector: (what) => place(what), querySelectorAll: () => chips.value.map((one) => place(one.key)) }
  const press = (key, more = {}) => box.pressed({ key, target: { selectionStart: globalThis.__search.typed.text.length }, preventDefault() {}, ...more })
  return { box, press, added, custom, focused, held, typed: globalThis.__search.typed, chips, leave: () => app.unmount() }
}

test('search field: the arrows walk the lines round, Enter takes the one lit, and Escape puts them away until more is typed', async () => {
  const { box, press, added, typed, leave } = fieldWith()
  press('Enter') // nothing typed: the records are read again
  assert.deepEqual(added.splice(0), ['again'])
  typed.text = 'ad'
  await nextTurn()
  const count = box.lines.length
  assert.ok(count >= 2)
  press('ArrowUp')
  assert.equal(box.look.at, count - 1)
  press('ArrowDown')
  assert.equal(box.look.at, 0)
  press('ArrowDown')
  press('Enter', { isComposing: true }) // a sign still being put together
  assert.deepEqual(added, [])
  press('Enter')
  assert.deepEqual(added, [box.lines[1].word])
  press('Escape')
  assert.deepEqual([box.lines.length, typed.text], [0, 'ad'])
  press('Enter')
  assert.equal(box.lines.length, count)
  press('Escape')
  typed.text = 'ada'
  await nextTurn()
  assert.ok(box.lines.length)
  leave()
})

test('search field: Escape forgets the pause that runs, and once the records are narrowed it empties the field that narrows them', async () => {
  const waiting = fieldWith()
  waiting.typed.text = 'ad'
  await nextTurn()
  waiting.press('Escape')
  assert.deepEqual([waiting.typed.text, waiting.box.lines.length, waiting.held], ['ad', 0, ['held']])
  waiting.press('Escape')
  assert.equal(waiting.typed.text, '')
  waiting.leave()
  const narrowed = fieldWith({ narrowedBy: [{ f: 'name', v: 'ad' }] })
  narrowed.typed.text = 'ad'
  await nextTurn()
  narrowed.typed.panel = true
  narrowed.press('Escape') // the panel first
  assert.deepEqual([narrowed.typed.panel, narrowed.typed.text], [false, 'ad'])
  narrowed.press('Escape')
  assert.equal(narrowed.typed.text, '')
  narrowed.leave()
})

test('search field: a link opens on its records with the right arrow, one of them is taken, and the left arrow closes it', async () => {
  const { box, press, added, typed, leave } = fieldWith()
  typed.text = 'ad'
  await nextTurn()
  box.look.at = box.lines.findIndex((line) => line.model)
  press('ArrowRight', { target: { selectionStart: 1 } }) // inside the word it moves in the word
  await nextTurn()
  assert.equal(asked.length, 0)
  press('ArrowRight')
  await nextTurn()
  assert.deepEqual([asked[0].model, asked[0].action, asked[0].body.name], ['res.partner', 'name_search', 'ad'])
  press('ArrowDown')
  press('Enter')
  assert.deepEqual(added, [{ f: 'partner_id', id: 7, l: 'Ada' }])
  const all = box.lines.length
  box.look.at -= 1
  press('ArrowLeft')
  await nextTurn()
  assert.equal(box.lines.length, all - 2)
  leave()
})

test('search field: Backspace takes the last chip away only from an empty field, and the arrows go to the chips', async () => {
  const dropped = []
  const facets = ['a', 'b'].map((key) => ({ key, words: [key], kind: 'filter', drop: () => dropped.push(key) }))
  const { box, press, focused, typed, leave } = fieldWith({ facets })
  typed.text = 'x'
  press('Backspace')
  assert.deepEqual(dropped, [])
  typed.text = ''
  press('Backspace')
  assert.deepEqual(dropped, ['b'])
  press('ArrowLeft')
  const chip = (key, at) => box.pressedChip({ key, target: 1, currentTarget: 1, preventDefault() {} }, facets[at], at)
  await chip('ArrowLeft', 1)
  await chip('ArrowRight', 1) // from the last one back to the field
  assert.deepEqual(focused, ['b', 'a', '.search'])
  await chip('Delete', 0)
  assert.deepEqual(dropped, ['b', 'a'])
  leave()
})

test('search field: a chip opens as rules to change; one whose conditions no rule can show says so', async () => {
  const taken = () => {}
  const { box, custom, leave } = fieldWith()
  await box.edit({ domain: null }) // a grouping has no conditions
  assert.equal(box.editing, null)
  await box.edit({ domain: [['name', 'ilike', 'a']], take: taken })
  assert.ok(box.editing.group)
  box.added({ domain: [['name', '=', 'b']], words: 'b' })
  assert.deepEqual([custom[0][0].words, custom[0][1], box.editing], ['b', taken, null])
  await box.edit({ domain: [['gone', '=', 1]], take: taken })
  assert.deepEqual([box.editing, globalThis.__said.length], [null, 1])
  leave()
})
