// Tests how things are found by typed words in Studio (apps/studio/editor/src/kit/finding.js and known-words.js), and that every box
// of Studio to type them in finds that way. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-finding.test.mjs
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { finds, plainly } from '../../apps/studio/editor/src/kit/finding.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { loadComponent, moduleOf } from '../../client/tests/component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
await import('vue') // before there is a document, which it would make elements of
globalThis.document = { documentElement: { dataset: {}, lang: 'en' } }
globalThis.Node = { ELEMENT_NODE: 1, TEXT_NODE: 3 }
const { foundFields, kindWords, partWords } = await import('../../apps/studio/editor/src/kit/known-words.js')
const { state } = await import('@client/shared/store.js')
const { parseXml } = await import('@client/views/xml.js')

test('small letters without accents are what is compared', () => {
  assert.deepEqual(['Café-Möbel', 'ÅNGSTRÖM', 'Ça va', 'plain 12'].map(plainly), ['cafe-mobel', 'angstrom', 'ca va', 'plain 12'])
})

test('every word that is typed has to be somewhere, in any order and in any of the texts', () => {
  const fits = (asked) => finds(asked, 'Café opening hours', undefined, '', 'Price list')
  assert.deepEqual(['hours OPEN', 'cafe,list', 'price café', 'ice', ' , ', ''].map(fits), [true, true, true, true, true, true])
  assert.deepEqual(['hours closed', 'undefined', 'cafe-list'].map(fits), [false, false, false])
  assert.deepEqual([finds('a'), finds('')], [false, true], 'without a text nothing fits but nothing')
})

test('a word of four letters may have one too many, a shorter one not, nor two', () => {
  assert.deepEqual(['videos', 'icons', 'faqs', 'maps'].map((asked) => finds(asked, 'video, icon, faq, map')), [true, true, true, true])
  assert.deepEqual(['ups', 'iconsx', 'xicon'].map((asked) => finds(asked, 'up, icon')), [false, false, false])
})

test('the first ten words count', () => {
  const ten = 'one two three four five six seven eight nine ten'
  assert.deepEqual([finds(`${ten} more`, ten), finds(`more ${ten}`, ten)], [true, false])
})

const FIELDS = [
  { name: 'born', label: 'Birthday', type: 'date' },
  { name: 'valid', label: 'Best before date', type: 'char' },
  { name: 'arrives', label: 'Arrival', type: 'datetime' },
  { name: 'note', label: 'Memo', type: 'text' },
]

test('a field is found by its kind too, behind those that are called so', () => {
  const namesOf = (asked) => foundFields(asked, FIELDS).map((field) => field.name)
  assert.deepEqual([namesOf(''), namesOf('date'), namesOf('BORN'), namesOf('memo description')], [['arrives', 'valid', 'born', 'note'], ['valid', 'arrives', 'born'], ['born'], ['note']])
  assert.deepEqual(foundFields('x', [{ name: 'odd', label: 'Odd', type: 'reference' }]), [], 'a kind without words is found by its name alone')
  assert.deepEqual(FIELDS.map((field) => field.name), ['born', 'valid', 'arrives', 'note'], 'what was given stays as it was')
})

// ---- the boxes of Studio ----

const part = (path) => loadComponent(new URL(`../../apps/studio/editor/src/${path}`, import.meta.url), {
  vue: moduleOf(`export * from '${import.meta.resolve('vue')}'\nexport const onMounted = () => {}`),
  '../kit/own-side.js': moduleOf('export const useSide = () => globalThis.side'),
  './PictureChoice.vue': moduleOf('export default {}'),
  './drawings.js': moduleOf('export const pictureOf = (name) => name'), // Vite reads the files
})
// What `list` gives of a part of the side, for each of the texts that are typed.
async function foundIn(path, side, props, list, asked) {
  globalThis.side = side
  const made = (await part(path)).setup(props, { emit() {} })
  return asked.map((words) => {
    made.find.value = words
    return list(made)
  })
}
const SCREENS = [{ action: 1, model: 'a', name: 'Café / Orders', links: ['x'], rules: true }, { action: 2, model: 'b', name: 'Café / Teams', links: ['x'], rules: true }]
const namesIn = (key) => (made) => made[key].value.map((one) => one.name)

test('each box that lists screens or roles takes the words in any order and without accents', async () => {
  const side = { offers: SCREENS, countable: SCREENS, kinds: SCREENS }
  const boxes = [['apps/EntryWork.vue', {}], ['apps/NewApp.vue', {}], ['dashboards/AddTile.vue', {}], ['flows/FlowPicker.vue', {}], ['screens/ButtonWork.vue', {}]]
  await inTurn(boxes, async ([path, props]) => {
    assert.deepEqual(await foundIn(path, side, props, namesIn('listed'), ['orders cafe', 'cafe', 'x']), [['Café / Orders'], ['Café / Orders', 'Café / Teams'], []], path)
  })
  const roles = SCREENS.map(({ action, name }) => ({ key: action, name }))
  assert.deepEqual(await foundIn('kit/PanelRoles.vue', side, { modelValue: [2], roles }, namesIn('offered'), ['orders cafe', 'cafe', ' ']), [['Café / Orders'], ['Café / Orders'], []], 'nothing typed offers no role')
  assert.deepEqual(await foundIn('apps/PictureChoice.vue', side, {}, (made) => made.listed.value.map((one) => one.key), ['rental cycling', 'hammers']), [['app-bike'], ['app-tool']])
})

test('a screen is found by its app and its own name together', async () => {
  const opens = (id) => ({ model: 'ir.actions.act_window', id })
  state.menus = [{ id: 1, name: 'Café', children: [{ name: 'Orders', action: opens(1) }, { name: 'Teams', action: opens(2) }] }, { id: 2, name: 'Notes', children: [{ name: 'Orders', action: opens(3) }] }]
  const list = (made) => made.apps.value.map(({ app, screens }) => `${app.name}: ${screens.map((one) => one.name).join(' ')}`)
  assert.deepEqual(await foundIn('screens/ScreenPicker.vue', {}, {}, list, ['orders cafe', 'orders', '', 'x']), [['Café: Orders'], ['Café: Orders', 'Notes: Orders'], ['Café: Orders Teams', 'Notes: Orders'], []])
})

const sideWith = (kind, view) => ({ kind, arch: parseXml(view), fields: Object.fromEntries(FIELDS.map((field) => [field.name, { ...field, searchable: true, sortable: true }])), names: { separator: 'Heading', group: 'Group', page: 'Tabs', button: 'Button' } })

test('the parts and fields that can be put on a form are found by what people call them', async () => {
  const list = (made) => [made.parts.value.join(' '), made.fields.value.map((field) => field.name).join(' ')]
  const form = sideWith('form', '<form><field name="note"/></form>')
  assert.deepEqual(await foundIn('screens/AddToScreen.vue', form, {}, list, ['', 'notebook', 'title', 'calendar', 'date']), [['separator group page button', 'arrives valid born'], ['page', ''], ['separator', ''], ['', 'born'], ['', 'valid arrives born']])
  assert.deepEqual(await foundIn('screens/AddToScreen.vue', sideWith('list', '<list/>'), {}, list, ['']), [['', 'arrives valid born note']], 'a list has no such parts')
  const groupings = (made) => made.groupings.value.map((field) => field.name).join(' ')
  assert.deepEqual(await foundIn('screens/AddToScreen.vue', sideWith('search', '<search/>'), {}, groupings, ['before best', 'arrival', 'x']), ['valid', 'arrives', ''])
})

test('the fields of a document are found by their kind as well', async () => {
  const paper = sideWith('document', '<document><field name="note"/></document>')
  const names = (key) => (made) => made[key].value.map((field) => field.name).join(' ')
  assert.deepEqual(await foundIn('screens/AddToPaper.vue', paper, {}, names('fields'), ['', 'date', 'note']), ['arrives valid born', 'valid arrives born', ''])
  assert.deepEqual(await foundIn('screens/FieldChoice.vue', paper, { kind: 'fact' }, names('listed'), ['date', 'description']), ['valid arrives born', 'note'])
})

test('every kind of field that can be put on a screen has its words, and every part of a form', () => {
  const kinds = ['char', 'text', 'html', 'integer', 'float', 'monetary', 'boolean', 'date', 'datetime', 'selection', 'many2one', 'many2many', 'one2many', 'binary', 'image']
  assert.deepEqual([Object.keys(kindWords()), Object.keys(partWords())], [kinds, ['separator', 'group', 'page', 'button']])
})
