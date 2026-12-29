// Dragging: a press becomes a drag once the pointer has gone far enough, and nothing listens any more when it is over.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

globalThis.requestAnimationFrame = () => 1
globalThis.cancelAnimationFrame = () => {}
globalThis.document = { documentElement: { classList: { add() {}, remove() {} } } }
const { dragFrom } = await import('../src/shared/drag.js')

let seen = []
const say = (type, more = {}) => globalThis.window.dispatchEvent(Object.assign(new Event(type, { cancelable: true }), more))
const pointTo = (x) => say('pointermove', { clientX: x, clientY: 0 })
const press = () => dragFrom({ button: 0, pointerType: 'mouse', clientX: 0, clientY: 0 }, { start: () => seen.push('start'), move: (x) => seen.push(x), drop: (x) => seen.push(`drop ${x}`), cancel: () => seen.push('cancel') })
beforeEach(() => {
  seen = []
  globalThis.window = new EventTarget()
})

test('a pointer that moved a little is a click, one that went further drags, and letting go ends it', () => {
  press()
  pointTo(5)
  assert.deepEqual(seen, [])
  pointTo(6)
  pointTo(40)
  say('pointerup')
  pointTo(90)
  say('pointerup')
  assert.deepEqual(seen, ['start', 6, 40, 'drop 40'])
})

const putBackBy = (end) => () => {
  press()
  pointTo(40)
  end()
  pointTo(90)
  assert.deepEqual(seen, ['start', 40, 'cancel'])
}
test('Escape puts back what was dragged, and it does not follow the pointer again', putBackBy(() => say('keydown', { key: 'Escape' })))
test('a pointer that is taken away puts it back as well', putBackBy(() => say('pointercancel')))
