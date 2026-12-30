// Unit tests of a choice with all its possibilities in sight: which one is marked, and what a press says.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

const RadioChoice = await partOf('../src/fields/RadioChoice.vue')
const choices = [{ value: 'one', label: 'One step' }, { value: 'two', label: 'Two steps' }]

test('every choice is in sight, the one that is chosen is marked, and a press says another', () => {
  const picked = []
  const app = createApp({ render: () => h('form', [1, 2].map((key) => h(RadioChoice, { key, choices, modelValue: 'two', label: 'Steps', 'onUpdate:modelValue': (value) => picked.push(value) }))) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const [first, second] = root.children[0].children
  assert.match(textOf(first), /One step.*Two steps/u)
  const boxes = first.children.filter((node) => node.tag === 'label').map((label) => label.children.find((node) => node.tag === 'input').given)
  assert.deepEqual(boxes.map((box) => box.checked), [false, true])
  boxes[0].onChange()
  assert.deepEqual(picked, ['one'])
  // Two of them on one form do not take each other's mark away.
  assert.equal(boxes[0].name, boxes[1].name)
  assert.notEqual(boxes[0].name, second.children.find((node) => node.tag === 'label').children.find((node) => node.tag === 'input').given.name)
  assert.deepEqual(problems(), [])
  app.unmount()
})
