// What the hub's log says about strangers and viewers, and how often; and the counts everything of a stranger is held by.
import assert from 'node:assert/strict'
import test from 'node:test'

import { hashPassword } from '../src/keys.mjs'
import { TRIES_BEFORE_WAITING, createLogins } from '../src/logins.mjs'
import { createHistoryPools, createWatchPool, endPools } from '../src/database.mjs'
import { createNotes } from '../src/notes.mjs'
import { startCollectorLoops, startRollupLoop } from '../src/schedulers.mjs'
import { createWindowCounts } from '../src/window-counts.mjs'
import { makeStubStore, postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'
import { doTimes, waitUntil } from '../../client/tests/waiting.js'

test('an event is said at once, then counted and said once a minute, each kind by itself', () => {
  const said = []
  const timers = []
  const note = createNotes({ say: (line) => said.push(line), timers: { set: (act, milliseconds) => timers.push({ act, milliseconds }) } })
  for (let count = 1; count <= 100; count += 1) {
    note('login', `wrong ${count}`)
  }
  note('full', 'full')
  assert.deepEqual(said, ['monitor: wrong 1', 'monitor: full'])
  assert.deepEqual(timers.map((timer) => timer.milliseconds), [60000, 60000])
  timers[0].act()
  assert.equal(said.at(-1), 'monitor: wrong 100 (99 times in the last minute, this the last)')
  timers[2].act() // a quiet minute
  timers[1].act()
  assert.equal(said.length, 3)
  assert.equal(timers.length, 3)
  note('login', 'again')
  assert.equal(said.at(-1), 'monitor: again')
})

test('the timer of the log keeps no hub running', () => {
  let isFree = false
  createNotes({ say: () => {}, timers: { set: () => ({ unref: () => {
    isFree = true
  } }) } })('login', 'x')
  assert.equal(isFree, true)
})

test('the log says who logged in and who removed a source, and of wrong ones only from where', async () => {
  const PASSWORD = 'a long password for ana'
  const said = []
  let isFull = false
  const checkPassword = async (password) => (isFull ? null : password === PASSWORD)
  const logins = createLogins({ viewers: new Map([['ana', hashPassword(PASSWORD)]]), clock: () => 0, checkPassword })
  const timers = { set: () => {}, clear: () => {} }
  const running = await startMonitorServer({ logins, timers, say: (line) => said.push(line) })
  const logIn = (login, password) => rawRequest({ port: running.port, method: 'POST', path: '/login', headers: { Host: 'localhost', 'Content-Type': 'application/json' }, body: JSON.stringify({ login, password }) })
  try {
    const [Cookie] = (await logIn('ana', PASSWORD)).headers['set-cookie'][0].split(';')
    await rawRequest({ port: running.port, method: 'DELETE', path: '/api/source/erp-1', headers: { Host: 'localhost', Cookie } })
    assert.deepEqual(said.splice(0), ['monitor: ana logged in from 127.0.0.1', 'monitor: ana removed the source "erp-1" and its history'])
    await doTimes(TRIES_BEFORE_WAITING + 1, () => logIn('my secret password', 'a wrong password'))
    isFull = true
    await logIn('ana', PASSWORD)
    await postReport(running.port, sampleStrataReport(), 'x'.repeat(40))
    assert.deepEqual(said, [
      'monitor: a wrong login or password from 127.0.0.1',
      'monitor: a login from 127.0.0.1 has to wait after too many wrong ones',
      'monitor: a login from 127.0.0.1 was not looked at: too many wait for their password to be checked',
      'monitor: a report from 127.0.0.1 came with a key that no [server:<name>] of monitor.conf has',
    ])
  } finally {
    await running.close()
  }
})

test('counts are kept for so many keys, and a full memory frees nobody', () => {
  let now = 0
  const counts = createWindowCounts({ clock: () => now, milliseconds: 1000, most: 3 })
  const first = counts.add('a', 5)
  now = 10
  counts.add('b')
  counts.add('c')
  assert.equal(counts.add('d'), null)
  assert.deepEqual(counts.of('d'), { count: 0, seconds: 0 })
  assert.deepEqual(counts.of('a'), { count: 5, seconds: 1 })
  assert.equal(counts.add('a').count, 6) // one that is there goes on
  now = 1000
  assert.deepEqual(counts.of('a'), { count: 0, seconds: 0 })
  assert.equal(counts.of('b').count, 1)
  assert.notEqual(counts.add('d'), null) // the place of a
  counts.takeBack(first) // of a minute that is over: nobody else's count
  assert.equal(counts.add('a'), null)
  now = 1010
  assert.equal(counts.add('a').count, 1)
  assert.equal(counts.add('b').count, 1)
})

test('a key whose count is all taken back gives up its place, and only its own', () => {
  let now = 0
  const counts = createWindowCounts({ clock: () => now, milliseconds: 1000, most: 1 })
  const two = counts.add('a', 2)
  counts.takeBack(two)
  assert.equal(counts.add('b'), null) // one is left
  counts.takeBack(two)
  const earlier = counts.add('b')
  assert.notEqual(earlier, null)
  now = 1000
  counts.add('b') // another minute's
  counts.takeBack(earlier)
  assert.equal(counts.of('b').count, 1)
})

test('a count begun before the clock was set back begins anew, also behind one that goes on', () => {
  let now = 10
  const counts = createWindowCounts({ clock: () => now, milliseconds: 1000, most: 2 })
  counts.add('goes on')
  now = 100
  counts.add('ahead', 5)
  now = 50
  assert.equal(counts.add('ahead').count, 1)
  assert.equal(counts.add('goes on').count, 2)
})

test('what fails again and again is said once a minute: requests, a watched PostgreSQL, the rolling up', async () => {
  const fail = async () => {
    throw new Error('no history')
  }
  const said = []
  const say = (line) => said.push(line)
  const running = await startMonitorServer({ store: makeStubStore({ recordReport: fail, listOverview: fail }), say })
  try {
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 500)
    await doTimes(3, async () => {
      assert.equal((await rawRequest({ port: running.port, path: '/api/overview' })).status, 500)
    })
  } finally {
    await running.close()
  }
  assert.deepEqual(said.splice(0), ['monitor: a request failed: no history'])

  // Runs a loop until it failed some times.
  const failOften = async (start) => {
    let failed = 0
    const loop = start(async () => {
      failed += 1
      return fail()
    })
    await waitUntil(() => failed >= 5, 'the fifth failure')
    await loop.stop()
    return said.splice(0)
  }
  assert.deepEqual(await failOften((rollUp) => startRollupLoop({ store: { rollUp }, log: say, intervalMs: 2 })), ['monitor: sample rollup failed: no history'])
  const collect = (query) => startCollectorLoops({ watches: [{ name: 'a' }, { name: 'b' }], createPool: () => ({ query, end: async () => {} }), store: {}, log: say, intervalMs: 2, queryTimeoutMs: 60000 })
  assert.deepEqual((await failOften(collect)).sort(), ['monitor: PostgreSQL watch "a" failed: no history', 'monitor: PostgreSQL watch "b" failed: no history'])
})

test('a connection lost again and again is said once for each use of a database', async () => {
  const said = []
  const say = (line) => said.push(line)
  const pools = createHistoryPools({ dbHost: 'localhost', dbPort: 1, dbUser: 'x', dbName: 'x', dbPassword: '' }, say)
  const watch = createWatchPool({ name: 'a', host: 'localhost', port: 1 }, undefined, say)
  try {
    for (let count = 0; count < 3; count += 1) {
      for (const pool of [pools.reports, pools.reading, watch]) {
        pool.emit('error', new Error('gone'))
      }
    }
    assert.deepEqual(said, ['monitor: history reports pool error: gone', 'monitor: history reading pool error: gone', 'monitor: watch "a" pool error: gone'])
  } finally {
    await endPools({ ...pools, watch })
  }
})

test('the work for one count does not grow with how many there are', ({ mock }) => {
  let now = 0
  let asked = 0
  // Counts how many entries are looked at.
  class CountedMap extends Map {
    *[Symbol.iterator]() {
      for (const entry of super[Symbol.iterator]()) {
        asked += 1
        yield entry
      }
    }
  }
  mock.property(globalThis, 'Map', CountedMap)
  const counts = createWindowCounts({ clock: () => now, milliseconds: 1000, most: 10000 })
  mock.restoreAll()
  for (let key = 0; key < 5000; key += 1) {
    counts.add(key)
  }
  asked = 0
  now = 999
  counts.add('one more')
  assert.equal(asked, 1)
})

test('a clock that was set back a little or a lot keeps nobody longer than their time', () => {
  let now = 5000
  const counts = createWindowCounts({ clock: () => now, milliseconds: 1000, most: 10 })
  counts.add('a')
  now = 4900
  assert.equal(counts.of('a').count, 0)
  counts.add('b') // before a, which was counted first
  now = 5000
  assert.equal(counts.add('a').count, 1)
  now = 5899
  assert.equal(counts.of('b').count, 1)
  now = 5900
  assert.equal(counts.of('b').count, 0)
  assert.equal(counts.add('b').count, 1)
})
