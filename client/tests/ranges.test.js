// Unit tests of the places typed in a list's counter (ranges.js, ListPlaces.vue): what they mean, how they read, and the box
// they are typed in. What a list then shows is in paging.test.js.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { createApp, opened, partOf } from './drawing.js'
import { loadComponent, moduleOf } from './component.js'
import { nextTurn } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.window = { addEventListener() {}, removeEventListener() {} }

const { cutToEnd, placesShown, readRange, textOfRange } = await import('../src/lists/ranges.js')
const { setFormats } = await import('../src/server/moments.js')

test('places are read as the person writes numbers, turned round where they are backwards, and nothing else is one', () => {
  assert.deepEqual(readRange('100-500'), { from: 99, size: 401 })
  assert.deepEqual(readRange(' 500 \u2013 100 '), { from: 99, size: 401 }) // a phone writes a longer dash
  assert.deepEqual(readRange('500'), { from: 499, size: 1 })
  assert.deepEqual(readRange('7-7'), { from: 6, size: 1 })
  assert.deepEqual(readRange('1,000-2,000'), { from: 999, size: 1001 })
  setFormats({ number_format: 'dot_comma' })
  assert.deepEqual([readRange('1.000-2.000'), placesShown(999, 2000)], [{ from: 999, size: 1001 }, '1.000-2.000'])
  setFormats({})
  for (const text of ['', ' ', '0', '0-5', '-5', '5-', '-5--1', '1-2-3', 'all', '1-x', '1.5', '1e999']) {
    assert.equal(readRange(text), null, text)
  }
  assert.deepEqual(readRange('9007199254740991'), { from: 3999999999, size: 1 }, 'no further than the server counts')
})

test('a range is cut to the last record, and reads as it was typed', () => {
  assert.deepEqual(cutToEnd({ from: 99, size: 401 }, 2000), { from: 99, size: 401 })
  assert.deepEqual(cutToEnd({ from: 99, size: 401 }, 100), { from: 99, size: 1 })
  assert.deepEqual(cutToEnd({ from: 99, size: 401 }, 99), { from: 98, size: 1 })
  assert.deepEqual([{ from: 99, size: 401 }, { from: 4, size: 1 }].map(textOfRange), ['100-500', '5'])
  assert.deepEqual([placesShown(0, 1), placesShown(0, 80), placesShown(999, 2000)], ['1', '1-80', '1,000-2,000'])
})

const file = '../src/lists/ListPlaces.vue'
async function boxOf(words) {
  const ListPlaces = await loadComponent(new URL(file, import.meta.url))
  const said = []
  const { got, close } = opened(ListPlaces, { words, chosen: false }, {}, (...what) => said.push(what))
  const pointed = []
  got.root.value = { querySelector: (selector) => ({ focus: () => pointed.push(selector), select: () => pointed.push('all of it') }) }
  return { got, said, pointed, close }
}

test('the counter becomes a box holding what is shown; Enter takes other places, Escape none, and the keyboard stays there', async () => {
  const { got, said, pointed, close } = await boxOf('1-80')
  got.begin()
  await nextTurn()
  assert.deepEqual([got.typed.value, pointed.splice(0)], ['1-80', ['.places-box', 'all of it']])
  got.typed.value = '100-500'
  got.end(true, true)
  got.end(true, false) // the box is gone, and says that it lost the keyboard
  await nextTurn()
  assert.deepEqual([said.splice(0), got.typed.value, pointed.splice(0)], [[['choose', '100-500']], null, ['.places', 'all of it']])
  const typeThen = (text, ...how) => {
    got.begin()
    got.typed.value = text
    got.end(...how)
  }
  typeThen('5', false, true)
  typeThen('1-80', true, true) // what is shown already
  typeThen('0', true, true)
  typeThen('', true, false)
  assert.deepEqual(said, [])
  typeThen('5', true, false) // a press somewhere else
  assert.deepEqual(said, [['choose', '5']])
  close()
})

test('the cross that leads back to all records stands there only while some are chosen', async () => {
  const drawn = async (chosen) => {
    const app = createApp(await partOf(file), { words: '100-500', chosen })
    const root = {}
    app.mount(root)
    const buttons = []
    const walk = (node) => {
      if (node.tag === 'button') {
        buttons.push(node.given['aria-label'])
      }
      (node.children || []).forEach(walk)
    }
    walk(root)
    app.unmount()
    return buttons
  }
  assert.deepEqual(await drawn(false), ['Records 100-500. Type which to show, like 100-500'])
  assert.deepEqual(await drawn(true), ['Records 100-500. Type which to show, like 100-500', 'Show all records'])
})

test('while a list shows only some places the gear puts those in a file, and says how many', async () => {
  const { session } = await import('../src/server/api.js')
  session.user = { uid: 1, may_export: true }
  globalThis.__panelSearch = { action: { res_model: 'm', name: 'Records' }, kind: 'list', kinds: ['list'], live: {}, fields: {}, view: { order: 'name' }, domain: () => [['a', '=', 1]], screens: { list: null, may: { read: true }, documents: [], printers: [] } }
  const ControlPanel = await loadComponent(new URL('../src/search/ControlPanel.vue', import.meta.url), { './search.js': moduleOf('export const theSearch = () => globalThis.__panelSearch') })
  const exportOf = (props) => {
    const { got, close } = opened(ControlPanel, { crumbs: [], picked: [], acts: [], sorts: [], shown: null, ...props })
    const part = got.gear.value.at(-1)
    return { got, close, title: part.title, item: part.items.at(-1) }
  }
  const all = exportOf({})
  all.item.run()
  assert.deepEqual([all.title, all.item.label, all.got.dialog.value, all.got.what.value], ['', 'Export all', 'export', { domain: [['a', '=', 1]], order: 'name' }])
  all.close()
  const some = exportOf({ picked: [7], shown: { count: 1401, ids: async () => new Float64Array([5, 6, 7]) } })
  assert.deepEqual([some.title, some.item.label, exportOf({ picked: [7] }).title], ['The list', 'Export the 1,401 shown', 'All of them'])
  await some.item.run()
  assert.deepEqual([some.got.dialog.value, some.got.what.value], ['export', { ids: [5, 6, 7] }])
  some.close()
  const refused = exportOf({ shown: { count: 3, ids: async () => null } }) // they could not be asked for, and that was said
  await refused.item.run()
  assert.equal(refused.got.dialog.value, '')
  refused.close()
})
