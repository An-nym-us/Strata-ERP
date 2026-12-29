// What a viewer's questions and the upkeep cannot do to the reports: take their connections to the history database.
import assert from 'node:assert/strict'
import test from 'node:test'

import { HISTORY_POOLS, createHistoryPools, endPools } from '../src/database.mjs'
import { HISTORY_OF_ALL, HISTORY_OF_SESSION } from '../src/history-slots.mjs'
import { SQL_ROLLBACK } from '../src/sql.mjs'
import { createMonitorStore } from '../src/storage.mjs'
import { makeStubStore, postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'
import { doTimes, waitUntil } from '../../client/tests/waiting.js'

const never = () => new Promise(() => {})

// A pool that answers every statement at once and says what it was asked and which clients were thrown away.
function readyPool({ fails = () => false } = {}) {
  const asked = []
  const released = []
  const query = async (statement) => {
    asked.push(statement)
    if (fails(statement)) {
      throw new Error('no answer')
    }
    return { rows: [], rowCount: 1 }
  }
  return { asked, released, query, connect: async () => ({ query, release: (isBroken) => released.push(isBroken) }) }
}

test('each use of the history database has connections of its own, with an end to every question', async () => {
  const stuck = { query: never, connect: never }
  const reports = readyPool()
  const store = createMonitorStore({ reports, reading: stuck, upkeep: stuck })
  await store.recordReport('erp-1', {}, new Date()) // while nothing else is answered
  await store.recordWatchSample('erp-db', {}, new Date())
  assert.equal(reports.asked.length, 8)
  const reading = readyPool()
  const pages = createMonitorStore({ reports: stuck, reading, upkeep: stuck })
  await pages.listOverview(new Date())
  await pages.listSeries({ source: 'erp-1', kind: 'strata', minutes: 15, now: new Date() })
  const upkeep = readyPool()
  const keeper = createMonitorStore({ reports: stuck, reading: stuck, upkeep })
  await keeper.initialize()
  await keeper.registerWatch('erp-db', new Date())
  await keeper.deleteSource('erp-1')
  await keeper.rollUp(new Date())

  const pools = createHistoryPools({ dbHost: 'localhost', dbPort: 1, dbUser: 'x', dbName: 'x', dbPassword: '' })
  try {
    assert.deepEqual(Object.keys(pools), ['reports', 'reading', 'upkeep'])
    for (const [use, pool] of Object.entries(pools)) {
      assert.equal(pool.options.max, HISTORY_POOLS[use].max)
      assert.ok(pool.options.statement_timeout > 0 && pool.options.query_timeout > pool.options.statement_timeout, use)
      assert.equal(pool.options.host, 'localhost')
      assert.equal(pool.listenerCount('error'), 1)
    }
    assert.ok(pools.reports.options.connectionTimeoutMillis + pools.reports.options.statement_timeout < 5000) // Strata's patience
  } finally {
    await endPools(pools)
  }
  assert.ok(Object.values(pools).every((pool) => pool.ended))
})

test('a connection that does not even roll back is not used again', async () => {
  const report = async (fails) => {
    const reports = readyPool({ fails })
    await createMonitorStore({ reports }).recordReport('erp-1', {}, new Date()).catch((error) => assert.equal(error.message, 'no answer'))
    return reports.released
  }
  assert.deepEqual(await report(() => false), [false])
  assert.deepEqual(await report((statement) => statement.includes('INSERT INTO monitor_sample')), [false])
  assert.deepEqual(await report((statement) => statement === SQL_ROLLBACK || statement.includes('INSERT INTO monitor_sample')), [true])
})

test('a session has two questions about history at a time and all have a few, while reports and pages go on', async () => {
  const waiting = []
  const store = makeStubStore({ listSeries: () => new Promise((done, failed) => {
    waiting.push({ done, failed })
  }) })
  let session = 'one'
  const logins = { any: true, sessionOf: () => ({ login: 'ana', id: session }) }
  const running = await startMonitorServer({ store, logins })
  const ask = () => rawRequest({ port: running.port, path: '/api/series?source=erp-1&kind=strata&minutes=129600' })
  // Asks as a session until it has so many waiting.
  const fill = async (id, count) => {
    session = id
    const answers = []
    const before = waiting.length
    await doTimes(count, async (index) => {
      answers.push(ask())
      await waitUntil(() => waiting.length > before + index, 'the question at the store')
    })
    return answers
  }
  try {
    const first = await fill('one', HISTORY_OF_SESSION)
    const tooMany = await ask()
    assert.equal(tooMany.status, 429)
    assert.equal(tooMany.headers['retry-after'], '1')
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 204)
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview' })).status, 200)
    waiting[0].done([])
    assert.equal((await first[0]).status, 200)
    const again = await fill('one', 1) // its place is free again
    waiting[1].failed(new Error('canceling statement due to statement timeout'))
    assert.equal((await first[1]).status, 500)
    const room = HISTORY_OF_ALL - 1 // `again` still waits
    const others = await doTimes(Math.ceil(room / HISTORY_OF_SESSION), (number) =>
      fill(`other${number}`, Math.min(HISTORY_OF_SESSION, room - (number * HISTORY_OF_SESSION))))
    session = 'last'
    assert.equal((await ask()).status, 429)
    waiting.forEach((one) => one.done([]))
    assert.ok((await Promise.all([...again, ...others.flat()])).every((answer) => answer.status === 200))
    const last = await fill('last', 1)
    waiting.at(-1).done([])
    assert.equal((await last[0]).status, 200)
  } finally {
    await running.close()
  }
})

test('pages are answered while a report is being stored', async () => {
  const running = await startMonitorServer({ store: makeStubStore({ recordReport: never }) })
  try {
    postReport(running.port, sampleStrataReport()).catch(() => {}) // never answered; closed with the server
    await Promise.all(['/', '/api/overview'].map(async (path) => {
      assert.equal((await rawRequest({ port: running.port, path })).status, 200, path)
    }))
  } finally {
    await running.close()
  }
})
