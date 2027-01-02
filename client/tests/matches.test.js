// Unit tests of the matches under a relation box: two quick searches keep only the newest answer, and
// a hide that has not happened yet is called off when the box is focused again.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { rememberValues, settlePromises } from './waiting.js'

import { ref } from 'vue'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api } = await import('../src/server/api.js')
const { useMatches } = await import('../src/shared/matches.js')

const flush = () => settlePromises(2)

// Timers that only run when the test says so; `clearTimeout` marks one as called off.
function heldTimers() {
  const restore = rememberValues(globalThis, 'setTimeout', 'clearTimeout')
  const actualClear = globalThis.clearTimeout
  const timers = []
  globalThis.setTimeout = (run, after) => {
    const timer = { run, after, called: false, cancelled: false }
    timers.push(timer)
    return timer
  }
  globalThis.clearTimeout = (timer) => {
    if (timer && timer.called !== undefined) {
      timer.cancelled = true
    } else if (timer !== undefined) {
      actualClear(timer)
    }
  }
  return {
    timers,
    run: (after) => timers.filter((timer) => !timer.cancelled && !timer.called && timer.after === after).forEach((timer) => {
      timer.called = true
      timer.run()
    }),
    restore,
  }
}

test('an older failed search does not clear the matches a newer one found', async () => {
  const timers = heldTimers()
  const answers = []
  const putBack = rememberValues(api, 'model')
  api.model = (model, action, body, quiet, signal) => new Promise((resolve, reject) => {
    answers.push({ resolve, reject, body, signal })
  })
  try {
    const matches = useMatches(() => 'res.partner', () => [])
    matches.state.typed = 'new'
    matches.show()
    timers.run(150)
    matches.state.typed = 'newer'
    matches.ask()
    timers.run(150)
    assert.deepEqual(answers.map((one) => one.body.name), ['new', 'newer'])
    assert.deepEqual(answers.map((one) => one.signal.aborted), [true, false]) // the browser lets go of the older one
    answers[1].resolve({ result: [[2, 'Newer']] })
    await flush()
    assert.deepEqual(matches.state.found, [[2, 'Newer']])
    answers[0].reject(new Error('the older search failed'))
    await flush()
    assert.deepEqual(matches.state.found, [[2, 'Newer']])
    // The newest request may replace the matches, and its own failure clears them.
    matches.ask()
    timers.run(150)
    answers[2].reject(new Error('the newest search failed'))
    await flush()
    assert.deepEqual(matches.state.found, [])
    // The older of two successful answers arriving late does not replace the newer one.
    matches.ask()
    timers.run(150)
    matches.ask()
    timers.run(150)
    answers[4].resolve({ result: [[3, 'Newest']] })
    await flush()
    answers[3].resolve({ result: [[4, 'Old']] })
    await flush()
    assert.deepEqual(matches.state.found, [[3, 'Newest']])
  } finally {
    putBack()
    timers.restore()
  }
})

test('a box that links to another kind of record forgets the matches of the kind before, and those still asked for', async () => {
  const timers = heldTimers()
  const answers = []
  const putBack = rememberValues(api, 'model')
  api.model = (model) => new Promise((resolve) => {
    answers.push({ model, resolve })
  })
  try {
    const kind = ref('res.partner')
    const matches = useMatches(() => kind.value, () => [])
    matches.ask()
    timers.run(150)
    answers[0].resolve({ result: [[7, 'A person']] })
    await flush()
    assert.deepEqual(matches.state.found, [[7, 'A person']])
    matches.ask()
    timers.run(150)
    kind.value = 'product.product'
    assert.deepEqual(matches.state.found, [], 'nothing of the kind before can be picked')
    answers[1].resolve({ result: [[8, 'Another person']] })
    await flush()
    assert.deepEqual(matches.state.found, [])
    matches.ask()
    timers.run(150)
    answers[2].resolve({ result: [[9, 'A product']] })
    await flush()
    assert.deepEqual([answers[2].model, matches.state.found], ['product.product', [[9, 'A product']]])
  } finally {
    putBack()
    timers.restore()
  }
})

test('with fewer letters than the view asks for nothing is searched, and the box says how many it wants', async () => {
  const timers = heldTimers()
  const answers = []
  const putBack = rememberValues(api, 'model')
  api.model = (model, action, body) => new Promise((resolve) => {
    answers.push({ resolve, name: body.name })
  })
  try {
    const { state, show, ask } = useMatches(() => 'res.partner', () => [], () => [], () => 3)
    const type = (typed) => {
      state.typed = typed
      ask()
      timers.run(150)
    }
    show()
    timers.run(150)
    assert.deepEqual([answers.length, state.wants], [0, 3])
    type(' ab ') // spaces around are no letters
    assert.deepEqual([answers.length, state.wants], [0, 3])
    type('abc')
    assert.deepEqual([answers.map((one) => one.name), state.wants], [['abc'], 0])
    type('ab') // before the server answered: what it finds is not shown any more
    answers[0].resolve({ result: [[1, 'Abc']] })
    await flush()
    assert.deepEqual([state.found, state.wants, answers.length], [[], 3, 1])
    type('äöü')
    answers[1].resolve({ result: [[2, 'Äöü']] })
    await flush()
    assert.deepEqual(state.found, [[2, 'Äöü']])
    type('')
    assert.deepEqual([state.found, state.wants], [[], 3])
  } finally {
    putBack()
    timers.restore()
  }
})

test('focusing the box again calls off a hide that has not run yet', async () => {
  const timers = heldTimers()
  const putBack = rememberValues(api, 'model')
  api.model = async () => ({ result: [] })
  try {
    const matches = useMatches(() => 'res.partner', () => [])
    matches.show()
    matches.hide()
    matches.show()
    assert.equal(matches.state.open, true)
    timers.run(150)
    await flush()
    assert.equal(matches.state.open, true)
    // Without another focus the hide does close it.
    matches.hide()
    timers.run(150)
    await flush()
    assert.equal(matches.state.open, false)
  } finally {
    putBack()
    timers.restore()
  }
})
