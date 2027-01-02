// Unit tests of yes or no as a switch: what it tells who does not see it, what a press says, and that the row under it stays as it is.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h } from 'vue'

import { createApp, partOf, watchDrawing } from './drawing.js'

const SwitchButton = await partOf('../src/fields/SwitchButton.vue')

// The switch with these props: its button, and what a press on it said and whether the row heard of it.
function switchWith(props) {
  const said = []
  const app = createApp({ render: () => h(SwitchButton, { label: 'Active', ...props, 'onUpdate:modelValue': (value) => said.push(value) }) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const [button] = root.children
  let isHeard = true
  button.given.onClick({ stopPropagation: () => (isHeard = false) })
  assert.deepEqual(problems(), [])
  app.unmount()
  return { button, said, isHeard }
}

test('a switch is a button that says its name and whether it is on', () => {
  const { button } = switchWith({ modelValue: true })
  assert.equal(button.tag, 'button') // so Space and Enter press it
  assert.deepEqual([button.given.type, button.given.role, button.given['aria-label']], ['button', 'switch', 'Active'])
  const told = [true, false, null, undefined].map((modelValue) => switchWith({ modelValue }).button.given['aria-checked'])
  assert.deepEqual(told, [true, false, false, false]) // of an empty field too: a switch that says neither is none
})

test('a press says the other of the two, and the row or card it stands in hears nothing of it', () => {
  assert.deepEqual([true, false, null].map((modelValue) => switchWith({ modelValue }).said), [[false], [true], [true]])
  assert.equal(switchWith({ modelValue: true }).isHeard, false)
})

test('in a row that is typed in the switch is one of its boxes, and Enter presses it and does not leave the row', () => {
  const { button } = switchWith({ modelValue: true })
  const reaches = (key) => {
    let isHeard = true
    button.given.onKeydown({ key, stopPropagation: () => (isHeard = false) })
    return isHeard
  }
  assert.deepEqual(['Enter', 'Escape', 'Tab'].map(reaches), [false, true, true])
  const row = readFileSync(new URL('../src/lists/RowEditor.vue', import.meta.url), 'utf8')
  assert.match(row, /const REACHED = '[^\n]*button\[role="switch"\]:not\(\[disabled\]\)/u)
})

test('a switch that may not be changed is a disabled button', () => {
  assert.deepEqual([true, false].map((disabled) => switchWith({ modelValue: true, disabled }).button.given.disabled), [true, false])
})

test('the switch and the bar follow the way the page is read, take their colours from colours.css and stand still when asked', () => {
  const style = readFileSync(new URL('../src/fields/numbers.css', import.meta.url), 'utf8')
  assert.doesNotMatch(style, /#[0-9a-fA-F]{3,8}\b|\b(?:rgb|rgba|hsl|hsla)\(/u)
  assert.doesNotMatch(style, /\b(?:left|right)\b|translateX/u)
  assert.match(style, /\[aria-checked='true'\] i::before \{\s*inset-inline-start:/u, 'the place of the knob tells it, not the colour alone')
  assert.match(style, /i::before \{[^}]*box-sizing: border-box;[^}]*width: 14px;/u, 'the knob is as large as it says, its border too')
  const moving = [...style.matchAll(/([^{}]+)\{[^{}]*transition: (?!none)/gu)].map((found) => found[1].replace(/\/\*[\s\S]*?\*\//gu, '').trim())
  const still = /@media \(prefers-reduced-motion: reduce\) \{\s*([^{]+)\{\s*transition: none;/u.exec(style)[1].split(',').map((one) => one.trim())
  assert.deepEqual(still, moving)
})
