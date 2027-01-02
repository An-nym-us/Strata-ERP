// Unit tests of a chart's bars: on a phone they lie under each other, each below its whole name, and the drawing is as high as
// they need; on a computer they stand, and a line or a pie is drawn the same on both.
import assert from 'node:assert/strict'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.getComputedStyle = () => ({ getPropertyValue: (name) => name })
const { device } = await import('../src/shared/device.js')
const { configOf, lyingBars } = await import('../src/charts/draw.js')
globalThis.document = { documentElement: {} } // what the colours are read from; Vue must not find it while it loads

const name = 'The Royal Society for the Preservation of Historic Lighthouses'
const shownAs = (kind, { by = null, stacked = false, parts = 1 } = {}) => ({
  chart: { kind, by, stacked, measure: { name: 'total', label: 'Total', field: { type: 'float' } } },
  xs: [{ label: 'Ada', total: 1 }, { label: name, total: 2 }],
  parts: Array.from({ length: parts }, (_, at) => ({ key: at, label: `Part ${at}`, slot: at, values: [1, 2], total: 3 })),
  total: 3,
  off: [],
})

test('on a computer bars stand and nothing says how high the drawing is', () => {
  device.phone = false
  assert.equal(lyingBars(shownAs('bar')), null)
  const { options, data } = configOf(shownAs('bar', { by: {}, stacked: true, parts: 2 }), () => [], null)
  assert.equal(options.indexAxis, 'x')
  assert.equal(options.interaction.axis, 'x')
  assert.equal(options.scales.x.ticks.callback(1).length, 22, 'a long name is cut')
  assert.equal(options.scales.x.ticks.mirror, undefined)
  assert.deepEqual(data.datasets[0].borderWidth, { top: 2 })
  assert.equal(data.datasets[0].maxBarThickness, 44)
})

test('up to twelve bars are each named, and of more as many as there is room for', () => {
  device.phone = false
  const skipsOf = (many) => {
    const shown = shownAs('bar')
    shown.xs = Array.from({ length: many }, (_, at) => ({ label: `Customer ${at}`, total: 1 }))
    return configOf(shown, () => [], null).options.scales.x.ticks.autoSkip
  }
  assert.deepEqual([1, 12, 13].map(skipsOf), [false, false, true])
})

test('on a phone bars lie, with room for more of the name over each, and more of them make the drawing higher', () => {
  device.phone = true
  const { options, data } = configOf(shownAs('bar', { by: {}, stacked: true, parts: 2 }), () => [], null)
  assert.equal(options.indexAxis, 'y')
  assert.equal(options.interaction.axis, 'y')
  assert.equal(options.scales.y.ticks.callback(1).length, 44)
  assert.equal(options.scales.y.ticks.callback(0), 'Ada')
  assert.equal(options.scales.y.ticks.callback(2), '')
  assert.equal(options.scales.y.ticks.autoSkip, false, 'every bar has its name')
  assert.equal(options.scales.x.beginAtZero, true, 'the numbers go along the other axis')
  assert.deepEqual(data.datasets[0].borderWidth, { right: 2 })
  const one = lyingBars(shownAs('bar'))
  assert.equal(lyingBars(shownAs('bar', { by: {}, stacked: true, parts: 3 })).high, one.high, 'parts on top of each other take no more')
  const beside = lyingBars(shownAs('bar', { by: {}, parts: 3 }))
  assert.equal(beside.together, 3 * beside.thick)
  assert.ok(beside.high > one.high)
  const more = shownAs('bar')
  more.xs = [...more.xs, ...more.xs]
  assert.equal(lyingBars(more).high - one.high, 2 * (one.together + 34))
  // over the bars beside each other, not in them
  assert.ok(-configOf(shownAs('bar', { by: {}, parts: 3 }), () => [], null).options.scales.y.ticks.labelOffset > beside.together / 2)
})

test('a line and a pie do not lie down on a phone', () => {
  device.phone = true
  for (const kind of ['line', 'pie']) {
    assert.equal(lyingBars(shownAs(kind)), null, kind)
    assert.equal(configOf(shownAs(kind), () => [], null).options.indexAxis, 'x', kind)
  }
})
