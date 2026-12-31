// Unit tests of the button that copies a text: what it copies, how long it says so, and what it says where the browser refuses.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, nextTick, shallowReactive } from 'vue'
import { createApp, textOf, watchDrawing } from './drawing.js'
import { inTurn } from '../src/shared/in-turn.js'
import { rememberValues, settlePromises } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { default: CopyButton } = await import('../src/shared/CopyButton.vue')
const { state } = await import('../src/shared/store.js')

const press = { stopPropagation() {} }

// The button with `given`, in a browser whose clipboard is `clipboard`; the clock is the test's own.
function drawn(context, given, clipboard) {
  context.after(rememberValues(globalThis, 'navigator'))
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { clipboard } })
  context.mock.timers.enable({ apis: ['setTimeout'] })
  state.message = null
  const props = shallowReactive(given)
  const app = createApp({ render: () => h('div', [h(CopyButton, { ...props })]) })
  const said = watchDrawing(app)
  const root = {}
  app.mount(root)
  const frame = () => root.children[0].children.find((node) => node.tag === 'span')
  const button = () => frame().children.find((node) => node.tag === 'button')
  return {
    app, frame, button,
    // Another text stands in the field now.
    holds: (text) => {
      props.text = text
      return nextTick()
    },
    sign: () => button().children[0].children[0].given.d,
    status: () => textOf(frame().children.find((node) => node.given.role === 'status')).trim(),
    pressed: async () => {
      button().given.onClick(press)
      await settlePromises(10)
      await nextTick()
    },
    noProblems: () => assert.deepEqual(said(), []),
  }
}

// A clipboard that keeps what is written to it.
function keeping() {
  const kept = []
  return { kept, writeText: async (text) => kept.push(text) }
}

test('a press copies the text and says so for two seconds, by a sign and in words', async (context) => {
  const clipboard = keeping()
  const page = drawn(context, { text: 'ABC-1', what: 'Reference' }, clipboard)
  assert.deepEqual([page.button().given['aria-label'], page.button().given.title, page.button().given.type, page.status()], ['Copy Reference', 'Copy Reference', 'button', ''])
  const before = page.sign()
  await page.pressed()
  assert.deepEqual([clipboard.kept, page.status(), state.message], [['ABC-1'], 'Copied', null])
  assert.notEqual(page.sign(), before)
  context.mock.timers.tick(1999)
  await nextTick()
  assert.equal(page.status(), 'Copied')
  context.mock.timers.tick(1)
  await nextTick()
  assert.deepEqual([page.status(), page.sign()], ['', before])
  page.noProblems()
  page.app.unmount()
})

test('a second press says it for two seconds more', async (context) => {
  const page = drawn(context, { text: 'ABC-1', what: 'Reference' }, keeping())
  await page.pressed()
  context.mock.timers.tick(1500)
  await page.pressed()
  context.mock.timers.tick(1500)
  await nextTick()
  assert.equal(page.status(), 'Copied')
  page.app.unmount()
})

test('another text in its place is not said to be copied, and is what the next press copies', async (context) => {
  const clipboard = keeping()
  const page = drawn(context, { text: 'ABC-1', what: 'Reference' }, clipboard)
  await page.pressed()
  await page.holds('ABC-2')
  assert.equal(page.status(), '')
  await page.pressed()
  assert.deepEqual([clipboard.kept, page.status()], [['ABC-1', 'ABC-2'], 'Copied'])
  page.app.unmount()
})

test('a browser without a clipboard, and one that refuses, is told of, and nothing is said to be copied', async (context) => {
  const page = drawn(context, { text: 'ABC-1', what: 'Reference' }, keeping())
  await inTurn([undefined, { writeText: () => Promise.reject(new Error('not allowed')) }], async (clipboard) => {
    globalThis.navigator.clipboard = keeping()
    await page.pressed()
    assert.deepEqual([page.status(), state.message], ['Copied', null])
    globalThis.navigator.clipboard = clipboard
    await page.pressed()
    assert.equal(state.message.kind, 'error')
    assert.match(state.message.text, /did not let this be copied/u)
    assert.equal(page.status(), '', 'nor that the press before it copied')
    state.message = null
  })
  page.noProblems()
  page.app.unmount()
})

test('there is no button while there is no text', async (context) => {
  const page = drawn(context, { text: '', what: 'Reference' }, keeping())
  assert.equal(page.frame(), undefined)
  await page.holds(null)
  assert.equal(page.frame(), undefined)
  await page.holds(undefined)
  assert.equal(page.frame(), undefined)
  await page.holds('0')
  assert.ok(page.button())
  page.noProblems()
  page.app.unmount()
})

test('a press, by a finger or by a key, does not reach the row the button stands in', (context) => {
  const page = drawn(context, { text: 'ABC-1' }, keeping())
  const { onClick, onKeydown } = page.button().given
  const heard = []
  const event = (key) => ({ key, stopPropagation: () => heard.push(key) })
  onClick(event('press'))
  for (const key of ['Enter', ' ', 'Escape']) {
    onKeydown(event(key))
  }
  assert.deepEqual(heard, ['press', 'Enter', ' '], 'another key goes on to the row')
  assert.equal(page.button().given['aria-label'], 'Copy', 'of a field without a name')
  page.app.unmount()
})

test('a button that is gone leaves no clock running, also where the browser copied only after it went', async (context) => {
  const page = drawn(context, { text: 'ABC-1', what: 'Reference' }, keeping())
  context.mock.timers.reset() // the clock of this test only counts what runs on it
  const running = new Set()
  const { setTimeout: start, clearTimeout: stop } = globalThis
  context.after(rememberValues(globalThis, 'setTimeout', 'clearTimeout'))
  globalThis.setTimeout = (...args) => {
    const timer = start(...args)
    running.add(timer)
    return timer
  }
  globalThis.clearTimeout = (timer) => {
    running.delete(timer)
    stop(timer)
  }
  await page.pressed()
  assert.equal(running.size, 1)
  page.button().given.onClick(press)
  page.app.unmount()
  assert.equal(running.size, 0)
  await settlePromises(10)
  assert.equal(running.size, 0, 'nor once the second press has copied')
})
