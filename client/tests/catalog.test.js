// Unit tests of an order's catalogue: what is asked, that changes go one after the other and only the last number of a product,
// that a refusal puts back what the order says, and what stands on a card.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h } from 'vue'

import { loadModule, moduleOf } from './component.js'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { catalogOf } = await loadModule(new URL('../src/boards/catalog.js', import.meta.url), {
  '../server/api.js': moduleOf('export const api = { call: (...args) => globalThis.__catalog(...args) }'),
  '../shared/store.js': moduleOf('export async function attempt(work) { try { return await work() } catch { return undefined } }'),
})
const CatalogCount = await partOf('../src/boards/CatalogCount.vue')

// An order that keeps so many of each product, and what it was asked. `hold`: answers wait until they are let go.
function order({ hold = false, refuses = false } = {}) {
  const asked = []
  const waiting = []
  const kept = { 7: 0, 8: 2 }
  const cardOf = (id) => ({ quantity: kept[id], price: 2.5, unit: 'Units', symbol: '$', after: false, fixed: '' })
  globalThis.__catalog = async (model, ids, method, args) => {
    asked.push([method, ...args])
    assert.deepEqual([model, ids], ['sale.order', [5]])
    if (hold) {
      await new Promise((resolve) => {
        waiting.push(resolve)
      })
    }
    if (method === 'catalog_put') {
      if (refuses) {
        throw new Error('locked')
      }
      const [product, quantity] = args
      kept[product] = quantity
      return JSON.stringify({ [product]: cardOf(product) })
    }
    return JSON.stringify(Object.fromEntries(args[0].map((id) => [id, cardOf(id)])))
  }
  return { asked, waiting, kept }
}

test('each product is asked about once, a hundred at a time', async () => {
  const { asked } = order()
  const catalog = catalogOf('sale.order', 5)
  await catalog.show([7, 8])
  await catalog.show([7, 8])
  assert.deepEqual(asked, [['catalog_cards', [7, 8]]])
  assert.equal(catalog.cards[8].quantity, 2)
  await catalog.show(Array.from({ length: 150 }, (_, at) => 100 + at))
  assert.deepEqual(asked.slice(1).map(([, ids]) => ids.length), [100, 50])
})

test('of several presses only the last number is sent once the first is answered', async () => {
  const { asked, waiting, kept } = order({ hold: true })
  const catalog = catalogOf('sale.order', 5)
  const shown = catalog.show([7])
  waiting.shift()()
  await shown
  catalog.add(7, 1)
  catalog.add(7, 1)
  catalog.add(7, 1)
  assert.equal(catalog.cards[7].quantity, 3)
  await waitUntil(() => waiting.length)
  waiting.shift()()
  await waitUntil(() => waiting.length)
  assert.equal(catalog.cards[7].quantity, 3) // the answer to the first press does not take the others back
  waiting.shift()()
  await waitUntil(() => kept[7] === 3)
  assert.deepEqual(asked.slice(1), [['catalog_put', 7, 1], ['catalog_put', 7, 3]])
})

test('a number is never below none, and what the order refuses goes back to what it says', async () => {
  const { asked } = order({ refuses: true })
  const catalog = catalogOf('sale.order', 5)
  await catalog.show([7, 8])
  catalog.add(7, -1)
  assert.equal(asked.length, 1) // none less than none is nothing to send
  catalog.put(8, 9)
  await waitUntil(() => catalog.cards[8].quantity === 2)
  assert.deepEqual(asked.slice(1), [['catalog_put', 8, 9], ['catalog_cards', [8]]])
})

test('a card offers Add, then less and more, and only shows a number that cannot be changed here', () => {
  const puts = []
  const catalog = {
    cards: {
      1: { quantity: 0, price: 1234.5, unit: 'Units', symbol: '$', after: false, fixed: '' },
      2: { quantity: 3, price: 2, unit: 'kg', symbol: '€', after: true, fixed: '' },
      3: { quantity: 4, price: 2, unit: '', symbol: '$', after: false, fixed: 'on several lines' },
    },
    add: (product, more) => puts.push([product, more]),
    put: (product, quantity) => puts.push([product, 'to', quantity]),
  }
  const app = createApp({ render: () => h('div', [1, 2, 3, 4].map((product) => h(CatalogCount, { key: product, catalog, product, called: 'Lamp' }))) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const [none, some, fixed] = root.children[0].children
  const within = (node, tag) => [...(node.tag === tag ? [node] : []), ...(node.children || []).flatMap((one) => within(one, tag))]
  assert.match(textOf(none), /\$1,234\.50\s+\/ Units.*Add/u)
  assert.match(textOf(some), /2\.00 €\s+\/ kg/u)
  within(none, 'button')[0].given.onClick()
  within(some, 'button').forEach((button) => button.given.onClick())
  const [box] = within(some, 'input')
  const typed = (value) => {
    const target = { value }
    box.given.onChange({ target })
    return target.value
  }
  assert.equal(typed('2,5'), 3) // shown again as the catalogue has it
  assert.equal(typed('many'), 3)
  assert.equal(typed(' '), 3)
  assert.deepEqual(puts, [[1, 1], [2, -1], [2, 1], [2, 'to', 2.5]])
  assert.equal(within(fixed, 'button').length + within(fixed, 'input').length, 0)
  assert.deepEqual(problems(), [])
  app.unmount()
})
