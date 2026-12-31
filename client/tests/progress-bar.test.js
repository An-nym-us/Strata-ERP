// Unit tests of the bar that fills: how far it is drawn, what it tells who does not see it, and the number typed beside it.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, nextTick, shallowRef } from 'vue'

import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const ProgressBar = await partOf('../src/fields/ProgressBar.vue')

// The bar on a page that keeps what it says: its parts, and what was said.
function barOn(props) {
  const value = shallowRef(props.value)
  const said = []
  const keep = (next) => {
    value.value = next
    said.push(next)
  }
  const app = createApp({ render: () => h(ProgressBar, { label: 'Done', ...props, value: value.value, onEdit: keep }) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const [track, beside] = root.children[0].children
  const close = () => {
    assert.deepEqual(problems(), [])
    app.unmount()
  }
  return { track, beside, said, close, width: () => track.children[0].given.style.width }
}

// What the bar tells a screen reader: its least, most and present number, and the words for them.
const told = (track) => ['aria-valuemin', 'aria-valuemax', 'aria-valuenow', 'aria-valuetext'].map((name) => track.given[name])

test('a bar is filled as far as the number says, with its words beside it', () => {
  const shown = [
    [{ value: 40 }, '40%', ['0', 100, 40, '40\u00a0%'], '40\u00a0%'],
    [{ value: 40, most: 200 }, '20%', ['0', 200, 40, '40 / 200'], '40 / 200'],
    [{ value: 0 }, '0%', ['0', 100, 0, '0\u00a0%'], '0\u00a0%'],
    [{ value: 130 }, '100%', ['0', 100, 100, '130\u00a0%'], '130\u00a0%'],
    [{ value: -5, most: 0 }, '0%', ['0', 100, 0, '-5\u00a0%'], '-5\u00a0%'],
  ]
  for (const [props, width, aria, words] of shown) {
    const bar = barOn(props)
    assert.deepEqual([bar.width(), told(bar.track), textOf(bar.beside)], [width, aria, words])
    assert.deepEqual([bar.track.given.role, bar.track.given['aria-label'], bar.beside.tag], ['progressbar', 'Done', 'span'])
    bar.close()
  }
})

test('without a number the bar is empty and says none', () => {
  for (const value of [null, undefined, NaN]) {
    const bar = barOn({ value, most: 200 })
    assert.deepEqual([bar.width(), told(bar.track), textOf(bar.beside)], ['0%', ['0', 200, null, null], ''])
    bar.close()
  }
})

test('where it may be changed a box stands in place of the words, and the bar follows what is typed', async () => {
  const bar = barOn({ value: 40, most: 200, editable: true })
  const { given, tag } = bar.beside
  assert.deepEqual([tag, given.class, given.inputmode, given.value, given['aria-label']], ['input', 'f-input num', 'decimal', '40', 'Done'])
  const type = (text) => {
    const target = { value: text }
    bar.beside.given.onChange({ target })
    return target.value
  }
  assert.equal(type('1,000'), '1,000')
  assert.equal(type('12,50'), '12.5')
  assert.deepEqual(bar.said, [1000, 12.5])
  await nextTick()
  assert.deepEqual([bar.width(), bar.beside.given.value], ['6.25%', '12.5'])
  assert.deepEqual(['much', ''].map(type), ['12.5', '12.5']) // no number: the old one stays, and its text comes back
  assert.deepEqual(bar.said, [1000, 12.5])
  bar.close()
})

test('a press in the box does not open the row it stands in', () => {
  const bar = barOn({ value: 40, editable: true })
  let isHeard = true
  bar.beside.given.onClick({ stopPropagation: () => (isHeard = false) })
  assert.equal(isHeard, false)
  bar.close()
})
