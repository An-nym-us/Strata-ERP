// Unit tests of a choice drawn as buttons of which one is pressed: what a press says, where the Tab key stops, and what the keys do.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { h, nextTick, ref } from 'vue'
import { inTurn } from '../src/shared/in-turn.js'
import { createApp, textOf, watchDrawing } from './drawing.js'
import { rememberValues } from './waiting.js'

const { default: ChoiceButtons } = await import('../src/fields/ChoiceButtons.vue')
const choices = [{ value: 'low', label: 'Low' }, { value: 'middle', label: 'Middle' }, { value: 'high', label: 'High' }]

// The buttons on a page of their own, their value kept as a form keeps it; `said` is all they said, `focused` the place of each
// button a key went to.
function drawn(props) {
  const value = ref(props.modelValue)
  const said = []
  const focused = []
  const choose = (next) => {
    said.push(next)
    value.value = next
  }
  const app = createApp({ render: () => h(ChoiceButtons, { choices, label: 'Urgency', ...props, modelValue: value.value, 'onUpdate:modelValue': choose }) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const [group] = root.children
  const buttons = group.children.filter((node) => node.tag === 'button')
  buttons.forEach((button, at) => (button.focus = () => focused.push(at)))
  // Gives whether the browser was kept from what it does with the key itself.
  const key = (name, at, more = {}) => {
    let kept = false
    group.given.onKeydown({ key: name, target: buttons[at], currentTarget: { children: buttons }, preventDefault: () => (kept = true), ...more })
    return kept
  }
  const given = (name) => buttons.map((button) => button.given[name])
  return { app, group, buttons, said, focused, key, given, problems }
}

// Does `act` where the page is read in this direction.
async function readingTo(direction, act) {
  const putBack = rememberValues(globalThis, 'getComputedStyle')
  globalThis.getComputedStyle = () => ({ direction })
  try {
    await act()
  } finally {
    putBack()
  }
}

test('one button is pressed, a screen reader hears which, and a press says another', async () => {
  const { app, group, buttons, said, given, problems } = drawn({ modelValue: 'middle' })
  assert.deepEqual([group.given.role, group.given['aria-label'], textOf(group).replace(/\s+/gu, ' ').trim()], ['radiogroup', 'Urgency', 'Low Middle High'])
  assert.deepEqual([given('role'), given('type')], [['radio', 'radio', 'radio'], ['button', 'button', 'button']])
  assert.deepEqual(given('aria-checked'), [false, true, false])
  assert.deepEqual(given('tabindex'), [-1, 0, -1])
  buttons[2].given.onClick()
  await nextTick()
  assert.deepEqual([said, given('aria-checked'), given('tabindex')], [['high'], [false, false, true], [-1, -1, 0]])
  assert.match(buttons[2].given.class, /\bon\b/u)
  assert.doesNotMatch(buttons[1].given.class, /\bon\b/u)
  assert.deepEqual(problems(), [])
  app.unmount()
})

test('the pressed one pressed again empties the field, but not one that must be filled', async () => {
  const free = drawn({ modelValue: 'low' })
  free.buttons[0].given.onClick()
  await nextTick()
  assert.deepEqual([free.said, free.given('aria-checked')], [[null], [false, false, false]])
  free.app.unmount()
  const must = drawn({ modelValue: 'low', required: true })
  must.buttons[0].given.onClick()
  assert.deepEqual(must.said, [])
  must.buttons[1].given.onClick()
  assert.deepEqual(must.said, ['middle'])
  must.app.unmount()
})

test('with nothing chosen, or a value that is no choice, none is pressed and the Tab key stops at the first', () => {
  for (const modelValue of [null, undefined, 'gone', 0]) {
    const { app, given, problems } = drawn({ modelValue })
    assert.deepEqual([given('aria-checked'), given('tabindex'), problems()], [[false, false, false], [0, -1, -1], []])
    app.unmount()
  }
  const { app, buttons, problems } = drawn({ modelValue: null, choices: [] })
  assert.deepEqual([buttons.length, problems()], [0, []])
  app.unmount()
})

test('ids are choices as words are', () => {
  const { app, buttons, said, given, problems } = drawn({ modelValue: 7, choices: [{ value: 7, label: 'Ada' }, { value: 8, label: 'Bob' }] })
  buttons[1].given.onClick()
  assert.deepEqual([given('aria-checked'), said, problems()], [[true, false], [8], []])
  app.unmount()
})

test('the arrow keys go round, Home and End to the ends, and each chooses where it comes', () => readingTo('ltr', async () => {
  const { app, said, focused, key } = drawn({ modelValue: 'low' })
  const steps = [['ArrowRight', 0], ['ArrowDown', 1], ['ArrowRight', 2], ['ArrowLeft', 0], ['ArrowUp', 2], ['Home', 1], ['End', 0]]
  await inTurn(steps, async ([name, at]) => {
    assert.equal(key(name, at), true)
    await nextTick()
  })
  assert.deepEqual(focused, [1, 2, 0, 2, 1, 0, 2])
  assert.deepEqual(said, ['middle', 'high', 'low', 'high', 'middle', 'low', 'high'])
  key('End', 2) // it stands there: nothing is chosen, and above all nothing emptied
  assert.deepEqual([focused.length, said.length], [8, 7])
  app.unmount()
}))

test('where people read from right to left the arrows go to the side they show', () => readingTo('rtl', () => {
  const { app, focused, key } = drawn({ modelValue: 'low' })
  key('ArrowLeft', 0)
  key('ArrowRight', 1)
  key('ArrowRight', 0)
  key('ArrowDown', 0)
  key('ArrowUp', 1)
  assert.deepEqual(focused, [1, 0, 2, 1, 0])
  app.unmount()
}))

test('other keys, and the arrows with Alt and the like, are left to the browser', () => readingTo('ltr', () => {
  const { app, said, focused, key } = drawn({ modelValue: 'low' })
  assert.deepEqual([' ', 'Enter', 'Tab', 'a'].map((name) => key(name, 0)), [false, false, false, false])
  assert.deepEqual(['altKey', 'ctrlKey', 'metaKey', 'shiftKey'].map((held) => key('ArrowRight', 0, { [held]: true })), [false, false, false, false])
  assert.deepEqual([said, focused], [[], []])
  app.unmount()
}))

test('buttons that may not be pressed are said to be so, each of them', () => {
  const off = drawn({ modelValue: 'low', disabled: true })
  assert.deepEqual(off.given('disabled'), [true, true, true])
  off.app.unmount()
  const usual = drawn({ modelValue: 'low' })
  assert.deepEqual(usual.given('disabled'), [false, false, false])
  usual.app.unmount()
})
