// Unit tests of the two small drawings for cards: a share as a ring and a few bars out of a list, both from numbers of the server.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.window = { addEventListener() {}, removeEventListener() {} }

const FieldValue = await partOf('../src/fields/FieldValue.vue')
const ShareRing = await partOf('../src/shared/ShareRing.vue')
const SmallBars = await partOf('../src/charts/SmallBars.vue')

// What the widget draws of a value: its texts, its tooltips and the parts of the ring or the bars.
function drawn(widget, value, attrs = {}) {
  const app = createApp({ setup: () => () => h(FieldValue, { field: { name: 'x', label: 'Ready', type: widget === 'percentpie' ? 'float' : widget === 'badge' ? 'char' : 'json' }, attrs: { widget, ...attrs }, value, record: { x: value } }) })
  app.config.globalProperties.t = (text) => text
  app.component('ShareRing', ShareRing)
  app.component('SmallBars', SmallBars)
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const nodes = []
  const walk = (vnode) => {
    if (vnode && vnode.component) {
      walk(vnode.component.subTree)
    } else if (vnode) {
      nodes.push(vnode)
      ;[Array.isArray(vnode.children) ? vnode.children : []].flat().forEach(walk)
    }
  }
  walk(app._instance.subTree)
  const props = (name) => nodes.map((node) => (node.props || {})[name]).filter((one) => one !== undefined && one !== null)
  const out = { said: textOf(root).replace(/\s+/gu, ' ').trim(), titles: props('title'), dash: props('stroke-dasharray'), styles: props('style'), tones: nodes.filter((node) => node.type === 'i').map((node) => (node.props || {}).class || ''), aria: props('aria-label'), pills: props('class').filter((one) => /\bpill\b/u.test(one)) }
  assert.deepEqual(problems(), [])
  app.unmount()
  return out
}

test('a badge is a pill in the tone its view says, and nothing where there is no value', () => {
  const tones = { 'decoration-danger': "x == 'late'", 'decoration-muted': "x == 'over'" }
  assert.deepEqual(['late', 'over'].map((value) => drawn('badge', value, tones)).map((one) => [one.said, one.pills]), [['late', ['pill danger']], ['over', ['pill plain']]])
  assert.deepEqual(drawn('badge', '', tones).pills, [])
})

test('a share is a ring with its percentage, called what the field is', () => {
  const half = drawn('percentpie', 42.4)
  assert.deepEqual([half.said, half.titles], ['42%', ['Ready']])
  assert.deepEqual(half.dash, ['42.4 100'])
  assert.deepEqual(drawn('percentpie', 42, { string: 'Packed' }).titles, ['Packed'])
  assert.deepEqual(drawn('percentpie', 0).dash, []) // no dot of a round line end where nothing is done
  assert.deepEqual(drawn('percentpie', 130).dash, ['100 100'])
  assert.equal(drawn('percentpie', null).said, '')
})

test('small bars stand on one line, the longest as high as there is room', () => {
  const some = drawn('dashboard_graph', [{ label: 'Late', value: 4, tone: 'danger' }, { label: 'Today', value: 8 }, { label: 'Back', value: -8, tone: 'made up' }])
  assert.equal(some.said, 'Late Today Back')
  assert.deepEqual(some.titles, ['Late: 4', 'Today: 8', 'Back: -8'])
  assert.deepEqual(some.aria, ['Ready; Late: 4; Today: 8; Back: -8'])
  assert.deepEqual(some.styles, [{ height: '25%', bottom: '50%' }, { height: '50%', bottom: '50%' }, { height: '50%', bottom: '0%' }])
  assert.deepEqual(some.tones, ['danger', '', ''])
})

test('what is no list of numbers draws nothing, and a long list keeps to what a card has room for', () => {
  for (const wrong of [null, 'text', 7, {}, [], [null, 'x', { label: 'No number', value: '7' }, { value: Infinity }]]) {
    const nothing = drawn('dashboard_graph', wrong)
    assert.deepEqual([nothing.said, nothing.styles], ['', []])
  }
  assert.deepEqual(drawn('dashboard_graph', [{ label: 'None', value: 0 }]).styles, [{ height: '0%', bottom: '0%' }])
  assert.deepEqual(drawn('dashboard_graph', [{ value: 1.5 }]).titles, ['1.50'])
  const seven = Array.from({ length: 7 }, (_, at) => ({ label: `d${at}`, value: at }))
  assert.equal(drawn('dashboard_graph', seven).said, 'd0 d1 d2 d3 d4 d5 d6')
  const many = drawn('dashboard_graph', Array.from({ length: 40 }, (_, at) => ({ label: `d${at}`, value: 1 })))
  assert.deepEqual([many.said, many.styles.length], ['', 31])
})
