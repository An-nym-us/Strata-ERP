// Unit tests of a chart of amounts of money: its numbers have a sign where all that was added up is in one currency, and another
// number can be chosen to measure by.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { reactive, ref } from 'vue'

import { loadComponent, loadModule, moduleOf } from './component.js'
import { opened } from './drawing.js'
import { settlePromises } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { showMeasure } = await import('../src/charts/measures.js')
const { session } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')
const { parseXml } = await import('../src/views/xml.js')
const charts = new URL('../src/charts/', import.meta.url)
const { useTotals } = await loadModule(new URL('totals.js', charts), { '../search/search.js': moduleOf('export const useSearch = () => globalThis.chartSearch') })
const GraphView = await loadComponent(new URL('GraphView.vue', charts), { './totals.js': moduleOf('export const useTotals = (...given) => globalThis.chartTotals(...given)') })
globalThis.chartTotals = useTotals

const fields = {
  price: { name: 'price', label: 'Price', type: 'monetary', currency_field: 'coin', searchable: true, sortable: true },
  size: { name: 'size', label: 'Size', type: 'integer', searchable: true, sortable: true },
  coin: { name: 'coin', label: 'Currency', type: 'many2one', model: 'res.currency', searchable: true, sortable: true },
}

// A chart of 30 in three records whose currencies are said by `coins`: the least, the greatest, how many have one. `compared`: the
// two times set beside each other.
async function chartOf(coins, compared = null) {
  Object.assign(state, { currencies: { 'res.currency': { 1: { sign: '$', after: false, digits: 2 }, 2: { sign: '€', after: true, digits: 2 } } } })
  session.user = { companies: [] }
  const asked = []
  const view = reactive({ chart: '', group: '' })
  const ask = async (model, action, body) => {
    asked.push(body)
    return action === 'count' ? { count: 3 } : { groups: [body.aggregates.includes('coin:min') ? [3, ...coins()] : [30]] }
  }
  globalThis.chartSearch = { view, groupings: ref([]), comparing: ref(false), domain: () => [['size', '>', 1]], compared: () => compared, follow() {}, keep() {}, openWithin() {}, live: { begin() {}, ask } }
  const screens = { fields, graph: parseXml('<graph><field name="price" type="measure"/></graph>') }
  const { got, close } = opened(GraphView, { action: { id: 1, res_model: 'a.sale', names: {} }, screens, kind: 'graph', trail: {}, crumbs: [] })
  await settlePromises(20)
  return { got, close, view, asked, says: () => showMeasure(got.chart.value.measure, 30) }
}

test('the numbers of a chart have the sign all its records have, and none where they differ, lack one or no answer came', async () => {
  const says = async (coins) => {
    const chart = await chartOf(coins)
    chart.close()
    return chart.says()
  }
  assert.equal(await says(() => [2, 2, 3]), '30.00\u00a0€')
  assert.equal(await says(() => [1, 2, 3]), '30.00')
  assert.equal(await says(() => [2, 2, 2]), '30.00')
  assert.equal(await says(() => {
    throw new Error('not for you')
  }), '30.00')
  assert.equal(state.message, null, 'a sign that is not to be had is no trouble')
})

test('the currency is asked of the records there is a number of, of both times where two are compared', async () => {
  const one = await chartOf(() => [1, 1, 3])
  one.close()
  const askedOf = (chart) => chart.asked.filter((body) => body.aggregates?.includes('coin:min')).map((body) => body.domain)
  assert.deepEqual(askedOf(one), [[['size', '>', 1]]])
  const both = await chartOf(() => [1, 1, 3], { now: { domain: [['size', '=', 1]], label: 'Now' }, then: { domain: [['size', '=', 2]], label: 'Before' } })
  both.close()
  assert.deepEqual(askedOf(both), [['|', ['size', '=', 1], ['size', '=', 2]]])
})

test('another number is chosen to measure by', async () => {
  const { got, view, close } = await chartOf(() => [1, 1, 3])
  assert.deepEqual(got.measured.value, ['price'])
  got.measureBy('size')
  assert.deepEqual([view.chart, got.measured.value], ['bar,size,,,stacked,', ['size']])
  await settlePromises(20)
  close()
})
