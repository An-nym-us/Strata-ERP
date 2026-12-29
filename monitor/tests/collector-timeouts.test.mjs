// Watch collector timeouts: settings below the poll interval, a silent socket releasing the tick, and a bounded stop.
import assert from 'node:assert/strict'
import { EventEmitter } from 'node:events'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'

import {
  DEFAULT_COLLECT_INTERVAL_MS,
  WATCH_CONNECT_TIMEOUT_MS,
  WATCH_QUERY_TIMEOUT_MS,
  WATCH_SOCKET_TIMEOUT_MS,
  WATCH_STATEMENT_TIMEOUT_MS,
  createWatchPool,
  guardWatchSockets,
  historyPoolOptions,
  watchPoolOptions,
  watchTimeouts,
} from '../src/database.mjs'
import { COLLECT_INTERVAL_MS, startCollectorLoops } from '../src/schedulers.mjs'
import { withDeadline } from './support/helpers.mjs'

const WATCH = { name: 'erp-db', host: 'localhost', port: 5432, database: 'postgres', user: 'monitor', password: 'test-password' }

test("a PostgreSQL away from this computer is read only over TLS with its certificate checked; this computer's as it is", (context) => {
  for (const host of ['localhost', 'LOCALHOST', '127.0.0.1', '127.8.9.1', '::1', '[::1]', '/var/run/postgresql']) {
    assert.equal(watchPoolOptions({ ...WATCH, host }).ssl, false, host)
  }
  for (const host of ['db.example.com', '10.0.0.5', 'localhost.example.com', '127.0.0.1.example.com', '2001:db8::1', 'localho\u017ft']) {
    assert.deepEqual(watchPoolOptions({ ...WATCH, host }).ssl, { rejectUnauthorized: true }, host)
    assert.deepEqual(historyPoolOptions({ dbHost: host }).ssl, { rejectUnauthorized: true }, host)
  }
  const folder = mkdtempSync(join(tmpdir(), 'monitor-ca-'))
  context.after(() => rmSync(folder, { recursive: true, force: true }))
  const caFile = join(folder, 'ca.pem')
  writeFileSync(caFile, 'AUTHORITIES')
  assert.deepEqual(watchPoolOptions({ ...WATCH, host: 'db.example.com', caFile }).ssl, { rejectUnauthorized: true, ca: 'AUTHORITIES' })
  assert.equal(historyPoolOptions({ dbHost: 'localhost', dbCaFile: caFile }).ssl, false) // read only where it is used
  assert.throws(() => watchPoolOptions({ ...WATCH, host: 'db.example.com', caFile: join(folder, 'none.pem') }), /cannot be read/u)
})

test('watched query settings time out below the 5-second default poll interval and below a configured interval', () => {
  const options = watchPoolOptions(WATCH)
  assert.equal(COLLECT_INTERVAL_MS, 5000)
  assert.equal(DEFAULT_COLLECT_INTERVAL_MS, 5000)
  assert.equal(options.connectionTimeoutMillis, 4000)
  assert.equal(options.statement_timeout, 4000)
  assert.equal(options.query_timeout, 4000)
  assert.equal(options.max, 1)
  assert.equal(watchTimeouts(COLLECT_INTERVAL_MS).socketTimeoutMs, 4500)
  for (const timeout of [
    options.connectionTimeoutMillis,
    options.statement_timeout,
    options.query_timeout,
    watchTimeouts(COLLECT_INTERVAL_MS).socketTimeoutMs,
  ]) {
    assert.ok(timeout > 0, `timeout ${timeout}`)
    assert.ok(timeout < COLLECT_INTERVAL_MS, `timeout ${timeout} is not below the poll interval`)
  }
  const short = watchPoolOptions(WATCH, 1000)
  assert.equal(short.connectionTimeoutMillis, 800)
  assert.equal(short.statement_timeout, 800)
  assert.equal(short.query_timeout, 800)
  assert.equal(watchTimeouts(1000).socketTimeoutMs, 900)
  const long = watchPoolOptions(WATCH, 10000)
  assert.equal(long.connectionTimeoutMillis, WATCH_CONNECT_TIMEOUT_MS)
  assert.equal(long.statement_timeout, WATCH_STATEMENT_TIMEOUT_MS)
  assert.equal(long.query_timeout, WATCH_QUERY_TIMEOUT_MS)
  assert.equal(watchTimeouts(10000).socketTimeoutMs, WATCH_SOCKET_TIMEOUT_MS)
  assert.throws(() => watchTimeouts(1), /at least 2 ms/u)
})

test('the watch socket timeout is armed only while a query is checked out', () => {
  const pool = new EventEmitter()
  guardWatchSockets(pool, 1234)
  const timeouts = []
  let destroyed = null
  const stream = new EventEmitter()
  stream.setTimeout = (value) => timeouts.push(value)
  stream.destroy = (error) => {
    destroyed = error
  }
  const client = { connection: { stream } }
  pool.emit('connect', client)
  pool.emit('acquire', client)
  assert.deepEqual(timeouts, [1234])
  pool.emit('release', null, client)
  assert.deepEqual(timeouts, [1234, 0])
  pool.emit('acquire', client)
  stream.emit('timeout')
  assert.match(destroyed?.message ?? '', /socket timed out/u)
  pool.emit('release', new Error('query failed'), client)
  assert.deepEqual(timeouts, [1234, 0, 1234])
  pool.emit('release', null, client)
  assert.deepEqual(timeouts, [1234, 0, 1234, 0])
  pool.emit('connect', {})
  pool.emit('acquire', {})
  pool.emit('release', null, {})
})

test('a watch pool is created with the socket timeout guard attached', async () => {
  const pool = createWatchPool(WATCH)
  try {
    for (const event of ['connect', 'acquire', 'release']) {
      assert.ok(pool.listenerCount(event) > 0, event)
    }
  } finally {
    await pool.end()
  }
})

test('a query that never answers keeps the round busy and skips ticks until the query settles', async () => {
  let queryCount = 0
  let answerFirst
  const firstQuery = new Promise((resolvePromise) => {
    answerFirst = resolvePromise
  })
  const pool = {
    query: () => {
      queryCount += 1
      if (queryCount === 1) {
        return firstQuery
      }
      return Promise.resolve({ rows: [] })
    },
    end: async () => {},
  }
  const recorded = []
  const loops = startCollectorLoops({
    watches: [WATCH],
    createPool: () => pool,
    store: { recordWatchSample: async (...args) => recorded.push(args) },
    intervalMs: 60,
    queryTimeoutMs: 20,
    stopTimeoutMs: 60,
    log: () => {},
  })
  try {
    await new Promise((resolvePromise) => {
      setTimeout(resolvePromise, 180)
    })
    assert.equal(queryCount, 1) // the 20 ms race ended, but its PostgreSQL query is still outstanding
    assert.equal(recorded.length, 0)
    answerFirst({ rows: [] })
    await withDeadline(
      new Promise((resolvePromise) => {
        const timer = setInterval(() => {
          if (recorded.length > 0) {
            clearInterval(timer)
            resolvePromise()
          }
        }, 10)
      }),
      60000,
      'the collector did not run a round after the outstanding query settled',
    )
    assert.ok(queryCount >= 2)
  } finally {
    await loops.stop()
  }
})

test('a collector receives the configured collection interval when its pool is made', async () => {
  const seen = []
  let recorded
  const gotSample = new Promise((resolvePromise) => {
    recorded = resolvePromise
  })
  const loops = startCollectorLoops({
    watches: [WATCH],
    createPool: (_watch, intervalMs) => {
      seen.push(intervalMs)
      return { query: async () => ({ rows: [] }), end: async () => {} }
    },
    store: { recordWatchSample: async () => recorded() },
    intervalMs: 5000,
    log: () => {},
  })
  try {
    await withDeadline(gotSample, 60000, 'the collector did not complete its first round')
    assert.deepEqual(seen, [5000])
  } finally {
    await loops.stop()
  }
})

test('collector stop waits only its bounded time when queries and pools never settle', async () => {
  let announceQuery
  const queryStarted = new Promise((resolvePromise) => {
    announceQuery = resolvePromise
  })
  const pool = {
    query: () => {
      announceQuery()
      return new Promise(() => {})
    },
    end: () => new Promise(() => {}),
  }
  const loops = startCollectorLoops({
    watches: [WATCH],
    createPool: () => pool,
    store: {
      recordWatchSample: async () => {
        throw new Error('no sample may be recorded after stop')
      },
    },
    intervalMs: 60000,
    queryTimeoutMs: 60000,
    stopTimeoutMs: 30,
    log: () => {},
  })
  await queryStarted
  const startedAt = Date.now()
  await loops.stop()
  const elapsed = Date.now() - startedAt
  assert.ok(elapsed < 1000, `stop waited ${elapsed} ms`)
})
