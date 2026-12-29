// Rollup aggregation rules and the hub-written rollup loop, using a fake history pool for the SQL steps.
import assert from 'node:assert/strict'
import test from 'node:test'

import { ONE_MINUTE_STEP_SECONDS, TEN_SECOND_STEP_SECONDS, aggregateSamples, bucketStartMilliseconds, groupSamplesByBucket } from '../src/rollup.mjs'
import { ROLLUP_DELAY_MS, ROLLUP_READ_ROWS, rollUpSamples } from '../src/storage.mjs'
import { createFakeHistory } from './support/fake-history.mjs'

// Compares two floating point numbers with a small tolerance for weighted means.
function closeTo(actual, expected, message = '') {
  assert.ok(Math.abs(actual - expected) < 1e-9, `${message}: ${actual} is not ${expected}`)
}

// Builds a Strata report sample for one second.
function strataSample(second, overrides = {}) {
  const wave = second
  return {
    taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, second)),
    data: {
      host: { cpu_percent: 10 + wave, memory_used_bytes: 100 + wave, memory_total_bytes: 400, disk_free_bytes: 50, disk_total_bytes: 100 },
      requests: {
        count: 10 + wave,
        errors_4xx: wave,
        errors_5xx: wave % 2,
        window_seconds: 1,
        per_second: 10 + wave,
        errors_4xx_per_second: wave,
        errors_5xx_per_second: wave % 2,
        by_route: [
          { route: '/a', count: 10 + wave, p50_ms: 10 + wave, p95_ms: 20 + (wave * 2), p99_ms: 30 + (wave * 3) },
          ...(wave > 0 ? [{ route: '/b', count: wave, p50_ms: 5, p95_ms: 50, p99_ms: 80 }] : []),
        ],
      },
      sessions_open: 5 + wave,
      jobs: { queued: 1 + wave, running: 2, failed: wave },
      database: { pool_in_use: 1 + wave, pool_size: 10 + wave, wait_ms_p95: 2 + wave },
      ...overrides,
    },
  }
}

// Builds a PostgreSQL collector sample for one collection.
function postgresSample(overrides = {}, takenAt = new Date(Date.UTC(2026, 0, 1, 0, 0, 1))) {
  return {
    taken_at: takenAt,
    data: {
      commits: 100,
      rollbacks: 1,
      cache_hit_ratio: 0.9,
      deadlocks: 0,
      temp_bytes: 50,
      conflicts: 0,
      connections: { by_state: { idle: 2, active: 1 }, by_wait_event_type: { Client: 1 }, idle_in_transaction: 0 },
      oldest_transaction_seconds: 3,
      longest_statement_seconds: 2,
      waiting_locks: 0,
      database_size_bytes: 1000,
      frozen_xid_age: 10,
      in_recovery: false,
      replication_lag_seconds: 0,
      checkpoints: { timed: 1, requested: 0 },
      server: { version: '17.1', started_at: '2026-01-01T00:00:00.000Z' },
      statements_available: true,
      statements: [{ text: 'SELECT 1', calls: 2, mean_time_ms: 1, total_time_ms: 2 }],
      ...overrides,
    },
  }
}

test('bucket starts align to ten seconds and one minute', () => {
  assert.equal(bucketStartMilliseconds(Date.UTC(2026, 0, 1, 0, 0, 19, 999), TEN_SECOND_STEP_SECONDS), Date.UTC(2026, 0, 1, 0, 0, 10))
  assert.equal(bucketStartMilliseconds(Date.UTC(2026, 0, 1, 0, 0, 59, 999), ONE_MINUTE_STEP_SECONDS), Date.UTC(2026, 0, 1, 0, 0, 0))
  assert.equal(bucketStartMilliseconds(Date.UTC(2026, 0, 1, 0, 1, 0), ONE_MINUTE_STEP_SECONDS), Date.UTC(2026, 0, 1, 0, 1, 0))
  const groups = groupSamplesByBucket(
    [
      { source: 'b', kind: 'strata', taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 11)), data: {} },
      { source: 'a', kind: 'strata', taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 9)), data: {} },
      { source: 'a', kind: 'strata', taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 10)), data: {} },
    ],
    10,
  )
  assert.equal(groups.length, 3)
  assert.deepEqual(groups.map((group) => [group.source, group.bucketStart]), [
    ['a', Date.UTC(2026, 0, 1, 0, 0, 0)],
    ['a', Date.UTC(2026, 0, 1, 0, 0, 10)],
    ['b', Date.UTC(2026, 0, 1, 0, 0, 10)],
  ])
})

test('a Strata rollup sums request counters, weights route percentiles and averages gauges', () => {
  const rolled = aggregateSamples('strata', [strataSample(1), strataSample(2)])
  assert.equal(rolled.requests.count, 10 + 1 + 10 + 2)
  assert.equal(rolled.requests.errors_4xx, 3)
  assert.equal(rolled.requests.errors_5xx, 1)
  assert.equal(rolled.requests.window_seconds, 2)
  closeTo(rolled.requests.per_second, 23 / 2)
  closeTo(rolled.requests.errors_4xx_per_second, 1.5)
  closeTo(rolled.requests.errors_5xx_per_second, 0.5)
  const routeA = rolled.requests.by_route.find((route) => route.route === '/a')
  assert.equal(routeA.count, 23)
  closeTo(routeA.p50_ms, ((11 * 11) + (12 * 12)) / 23)
  closeTo(routeA.p95_ms, ((11 * 22) + (12 * 24)) / 23)
  closeTo(routeA.p99_ms, ((11 * 33) + (12 * 36)) / 23)
  const routeB = rolled.requests.by_route.find((route) => route.route === '/b')
  assert.deepEqual(routeB, { route: '/b', count: 3, p50_ms: 5, p95_ms: 50, p99_ms: 80 })
  closeTo(rolled.host.cpu_percent, 11.5)
  closeTo(rolled.host.memory_used_bytes, 101.5)
  assert.equal(rolled.host.memory_total_bytes, 400)
  closeTo(rolled.sessions_open, 6.5)
  closeTo(rolled.jobs.queued, 2.5)
  closeTo(rolled.jobs.failed, 1.5)
  closeTo(rolled.database.pool_in_use, 2.5)
  closeTo(rolled.database.wait_ms_p95, 3.5)
})

test('a Strata rollup keeps absent optional parts absent and has null rates without windows', () => {
  const hostOnly = { taken_at: new Date(), data: { host: strataSample(1).data.host } }
  const rolled = aggregateSamples('strata', [hostOnly, hostOnly])
  assert.deepEqual(Object.keys(rolled), ['host', 'rollup'])
  assert.equal(rolled.rollup.samples.host, 2)
  const noWindow = strataSample(1)
  delete noWindow.data.requests.window_seconds
  delete noWindow.data.requests.per_second
  const rateLess = aggregateSamples('strata', [noWindow])
  assert.equal(rateLess.requests.window_seconds, null)
  assert.equal(rateLess.requests.per_second, null)
  assert.equal(rateLess.requests.errors_4xx_per_second, null)
  assert.equal(rateLess.requests.count, 11)
})

test('rollup rates use only counts and windows of rated reports, also through a second rollup level', () => {
  const unrated = strataSample(2)
  unrated.data.requests.window_seconds = null
  unrated.data.requests.per_second = null
  unrated.data.requests.errors_4xx_per_second = null
  unrated.data.requests.errors_5xx_per_second = null
  const rated = strataSample(1)
  const ten = aggregateSamples('strata', [unrated, rated])
  assert.equal(ten.requests.count, 12 + 11)
  assert.equal(ten.requests.window_seconds, 1)
  assert.equal(ten.requests.per_second, 11)
  assert.equal(ten.requests.errors_4xx_per_second, 1)
  const otherTen = aggregateSamples('strata', [strataSample(3)])
  const minute = aggregateSamples('strata', [
    { taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 10)), data: ten },
    { taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 20)), data: otherTen },
  ])
  assert.equal(minute.requests.count, 12 + 11 + 13)
  assert.equal(minute.requests.window_seconds, 2)
  assert.equal(minute.requests.per_second, (11 + 13) / 2)
  assert.equal(minute.requests.errors_4xx_per_second, (1 + 3) / 2)
})

test('a minute rollup weights ten-second gauge means by how many samples shaped them', () => {
  const heavy = aggregateSamples('strata', Array.from({ length: 10 }, (_, index) => strataSample(10 + index)))
  const light = aggregateSamples('strata', [strataSample(0)])
  assert.equal(heavy.rollup.samples.host, 10)
  assert.equal(light.rollup.samples.host, 1)
  const minute = aggregateSamples('strata', [
    { taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 10)), data: heavy },
    { taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 0)), data: light },
  ])
  closeTo(minute.host.cpu_percent, ((10 * 24.5) + 10) / 11)
  closeTo(minute.sessions_open, ((10 * 19.5) + 5) / 11)
  closeTo(minute.jobs.queued, ((10 * (1 + 14.5)) + 1) / 11)
  assert.equal(minute.rollup.samples.host, 11)
  assert.equal(minute.rollup.samples.sessions_open, 11)
  assert.equal(minute.rollup.samples.jobs, 11)
})

test('a PostgreSQL rollup averages gauges and takes cumulative counters and statements from the newest sample', () => {
  const first = postgresSample()
  const second = postgresSample({
    commits: 120,
    rollbacks: 2,
    cache_hit_ratio: 0.7,
    deadlocks: 1,
    temp_bytes: 75,
    conflicts: 2,
    connections: { by_state: { idle: 4, active: 3, 'idle in transaction': 1 }, by_wait_event_type: { Client: 3 }, idle_in_transaction: 2 },
    oldest_transaction_seconds: 5,
    longest_statement_seconds: 4,
    waiting_locks: 2,
    database_size_bytes: 1200,
    frozen_xid_age: 12,
    in_recovery: true,
    replication_lag_seconds: 1,
    checkpoints: { timed: 2, requested: 1 },
    server: { version: '17.2', started_at: '2026-01-01T00:00:00.000Z' },
    statements: [{ text: 'SELECT 2', calls: 5, mean_time_ms: 2, total_time_ms: 10 }],
    collector_errors: { database_size: 'The size could not be read.' },
  }, new Date(Date.UTC(2026, 0, 1, 0, 0, 5)))
  const rolled = aggregateSamples('postgres', [second, first])
  assert.equal(rolled.commits, 120)
  assert.equal(rolled.rollbacks, 2)
  assert.equal(rolled.deadlocks, 1)
  assert.equal(rolled.temp_bytes, 75)
  assert.equal(rolled.conflicts, 2)
  assert.equal(rolled.database_size_bytes, 1200)
  assert.equal(rolled.frozen_xid_age, 12)
  assert.equal(rolled.in_recovery, true)
  assert.deepEqual(rolled.checkpoints, { timed: 2, requested: 1 })
  assert.deepEqual(rolled.server, { version: '17.2', started_at: '2026-01-01T00:00:00.000Z' })
  assert.equal(rolled.statements[0].text, 'SELECT 2')
  assert.equal(rolled.statements_available, true)
  assert.deepEqual(rolled.collector_errors, { database_size: 'The size could not be read.' })
  closeTo(rolled.connections.by_state.idle, 3)
  closeTo(rolled.connections.by_state.active, 2)
  closeTo(rolled.connections.by_state['idle in transaction'], 0.5)
  closeTo(rolled.connections.by_wait_event_type.Client, 2)
  closeTo(rolled.connections.idle_in_transaction, 1)
  closeTo(rolled.cache_hit_ratio, 0.8)
  closeTo(rolled.oldest_transaction_seconds, 4)
  closeTo(rolled.longest_statement_seconds, 3)
  closeTo(rolled.waiting_locks, 1)
  closeTo(rolled.replication_lag_seconds, 0.5)
  const cleared = aggregateSamples('postgres', [second, postgresSample({}, new Date(Date.UTC(2026, 0, 1, 0, 0, 6)))])
  assert.equal(Object.hasOwn(cleared, 'collector_errors'), false)
})

test('a minute rollup weights PostgreSQL gauge means by how many samples shaped them', () => {
  const heavySamples = Array.from({ length: 4 }, (_, index) => postgresSample({
    connections: { by_state: { idle: 10, active: 2 }, by_wait_event_type: { Client: 0 }, idle_in_transaction: 1 },
    cache_hit_ratio: 0.9,
    oldest_transaction_seconds: 4,
    waiting_locks: 2,
  }, new Date(Date.UTC(2026, 0, 1, 0, 0, index))))
  const lightSample = postgresSample({
    connections: { by_state: { idle: 0, active: 0 }, by_wait_event_type: { Client: 5 }, idle_in_transaction: 0 },
    cache_hit_ratio: 0.1,
    oldest_transaction_seconds: 0,
    waiting_locks: 0,
  }, new Date(Date.UTC(2026, 0, 1, 0, 0, 30)))
  const heavy = aggregateSamples('postgres', heavySamples)
  const light = aggregateSamples('postgres', [lightSample])
  assert.equal(heavy.rollup.samples.connections, 4)
  assert.equal(light.rollup.samples.connections, 1)
  const minute = aggregateSamples('postgres', [
    { taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 10)), data: heavy },
    { taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, 40)), data: light },
  ])
  closeTo(minute.connections.by_state.idle, 8)
  closeTo(minute.connections.by_state.active, 8 / 5)
  closeTo(minute.connections.by_wait_event_type.Client, 1)
  closeTo(minute.connections.idle_in_transaction, 0.8)
  closeTo(minute.cache_hit_ratio, ((4 * 0.9) + 0.1) / 5)
  closeTo(minute.oldest_transaction_seconds, 3.2)
  closeTo(minute.waiting_locks, 1.6)
  assert.equal(minute.rollup.samples.connections, 5)
  assert.equal(minute.rollup.samples.cache_hit_ratio, 5)
  assert.equal(minute.rollup.samples.oldest_transaction_seconds, 5)
})

test('the hub rolls raw samples into completed ten-second buckets, then into completed one-minute buckets', async () => {
  const rawRows = []
  for (let second = 0; second <= 55; second += 5) {
    rawRows.push({ source: 'erp-1', kind: 'strata', taken_at: new Date(Date.UTC(2026, 0, 1, 0, 0, second)), data: strataSample(second).data })
  }
  const rollupRows = []
  const pool = createFakeHistory(rawRows, rollupRows)

  const firstRun = await rollUpSamples(pool, new Date(Date.UTC(2026, 0, 1, 0, 0, 25)))
  assert.deepEqual(firstRun, { tenSecondBuckets: 2, minuteBuckets: 0 })
  assert.equal(rollupRows.filter((row) => row.step_seconds === 10).length, 2)
  const firstBucket = rollupRows.find((row) => row.step_seconds === 10 && row.taken_at.getTime() === Date.UTC(2026, 0, 1, 0, 0, 0))
  assert.equal(firstBucket.data.requests.count, 10 + 15) // seconds 0 and 5
  assert.equal(firstBucket.data.requests.window_seconds, 2)
  assert.equal(firstBucket.data.requests.per_second, (10 + 15) / 2)
  const secondBucket = rollupRows.find((row) => row.step_seconds === 10 && row.taken_at.getTime() === Date.UTC(2026, 0, 1, 0, 0, 10))
  assert.equal(secondBucket.data.requests.count, 20 + 25) // seconds 10 and 15

  const secondRun = await rollUpSamples(pool, new Date(Date.UTC(2026, 0, 1, 0, 1, 5)))
  assert.equal(secondRun.tenSecondBuckets, 4) // buckets 20, 30, 40 and 50 seconds: what is written is not read again
  assert.deepEqual(pool.read.slice(2), [8, 6]) // so many raw samples and ten-second rollups
  assert.equal(secondRun.minuteBuckets, 1)
  const minute = rollupRows.find((row) => row.step_seconds === 60)
  assert.equal(minute.taken_at.getTime(), Date.UTC(2026, 0, 1, 0, 0, 0))
  const expectedCount = rawRows.filter((row) => row.taken_at.getUTCMinutes() === 0).reduce((sum, row) => sum + row.data.requests.count, 0)
  assert.equal(minute.data.requests.count, expectedCount)
  assert.equal(minute.data.requests.window_seconds, rawRows.length)
  assert.equal(minute.data.requests.per_second, expectedCount / rawRows.length)
  closeTo(minute.data.sessions_open, rawRows.reduce((sum, row) => sum + row.data.sessions_open, 0) / rawRows.length)

  pool.read.length = 0
  assert.deepEqual(await rollUpSamples(pool, new Date(Date.UTC(2026, 0, 1, 0, 1, 5))), { tenSecondBuckets: 0, minuteBuckets: 0 })
  assert.deepEqual(pool.read, []) // nothing is asked for before the next bucket is over
})

test('a bucket is rolled up once a report that came at its end is surely stored', async () => {
  const at = (second) => ({ source: 'erp-1', kind: 'strata', taken_at: new Date(second * 1000), data: strataSample(second).data })
  const rawRows = [at(1), at(9)]
  const rollupRows = []
  const pool = createFakeHistory(rawRows, rollupRows)
  assert.equal(ROLLUP_DELAY_MS, 5000)
  assert.equal((await rollUpSamples(pool, new Date((10 * 1000) + ROLLUP_DELAY_MS - 1))).tenSecondBuckets, 0)
  rawRows.push(at(9.5)) // stored after its bucket ended
  assert.equal((await rollUpSamples(pool, new Date((10 * 1000) + ROLLUP_DELAY_MS))).tenSecondBuckets, 1)
  assert.equal(rollupRows[0].data.requests.count, 11 + 19 + 19.5)
})

test('sources are rolled up one after the other, some hundred samples at a time, and none is lost between', async () => {
  const start = Date.UTC(2026, 0, 1)
  const rawRows = ['erp-2', 'erp-1'].flatMap((source) =>
    Array.from({ length: 600 }, (_, index) => ({ source, kind: 'strata', taken_at: new Date(start + (index * 500)), data: strataSample(1).data })),
  )
  const rollupRows = []
  const pool = createFakeHistory(rawRows, rollupRows)
  await rollUpSamples(pool, new Date(start + (320 * 1000)))
  const tens = rollupRows.filter((row) => row.step_seconds === 10)
  assert.deepEqual(tens.map((row) => row.source), [...Array(30).fill('erp-1'), ...Array(30).fill('erp-2')])
  assert.deepEqual([...new Set(tens.map((row) => row.data.requests.count))], [20 * 11])
  assert.equal(rollupRows.filter((row) => row.step_seconds === 60).length, 10)
  assert.ok(Math.max(...pool.read) <= ROLLUP_READ_ROWS)

  const crowded = Array.from({ length: ROLLUP_READ_ROWS + 5 }, (_, index) => ({ source: 'old', kind: 'strata', taken_at: new Date(start + index), data: strataSample(1).data }))
  crowded.push({ source: 'old', kind: 'strata', taken_at: new Date(start + 10000), data: strataSample(1).data })
  assert.equal((await rollUpSamples(createFakeHistory(crowded), new Date(start + 30000))).tenSecondBuckets, 2) // more in one bucket than is read: it ends all the same
})

test('samples older than the raw tier keeps are not rolled up again after a long pause', async () => {
  const now = Date.UTC(2026, 0, 2)
  const at = (minutes) => ({ source: 'erp-1', kind: 'strata', taken_at: new Date(now - (minutes * 60000)), data: strataSample(1).data })
  const pool = createFakeHistory([at(61), at(59)], [{ source: 'erp-1', kind: 'strata', step_seconds: 10, taken_at: new Date(now - 7200000), data: {} }])
  assert.equal((await rollUpSamples(pool, new Date(now))).tenSecondBuckets, 1)
})

test('what was rolled up while the clock was ahead stops nothing once it is right again', async () => {
  const start = Date.UTC(2026, 0, 1)
  const row = (seconds, step) => ({ source: 'erp-1', kind: 'strata', step_seconds: step, taken_at: new Date(start + (seconds * 1000)), data: strataSample(1).data })
  const rollups = [row(-10, 10), row(3600, 10), row(-60, 60), row(3600, 60)]
  const pool = createFakeHistory(Array.from({ length: 60 }, (_, second) => row(second)), rollups)
  assert.deepEqual(await rollUpSamples(pool, new Date(start + (70 * 1000))), { tenSecondBuckets: 6, minuteBuckets: 1 })
  assert.deepEqual(await rollUpSamples(pool, new Date(start + (70 * 1000))), { tenSecondBuckets: 0, minuteBuckets: 0 }) // the last one that is over counts
})

test('a rollup from when the clock was ahead does not stand for the real one once its time comes', async () => {
  const start = Date.UTC(2026, 0, 1)
  const row = (seconds, step, data = strataSample(1).data) => ({ source: 'erp-1', kind: 'strata', step_seconds: step, taken_at: new Date(start + (seconds * 1000)), data })
  const isAhead = { ahead: true }
  const raw = [row(1), row(30, undefined, isAhead), row(600, undefined, isAhead)]
  const rollups = [row(0, 10, isAhead), row(10, 10, isAhead), row(604, 10, isAhead), row(605, 10, isAhead), row(0, 60, isAhead), row(605, 60, isAhead)]
  await rollUpSamples(createFakeHistory(raw, rollups), new Date(start + 5000)) // the first bucket is not over
  const left = (rows) => rows.map((one) => [(one.taken_at - start) / 1000, one.step_seconds])
  assert.deepEqual(left(raw), [[1, undefined], [30, undefined]]) // less than a minute ahead stays
  assert.deepEqual(left(rollups), [[605, 10], [605, 60]]) // ten minutes ahead waits: with a clock behind it is the history
  await rollUpSamples(createFakeHistory(raw, rollups), new Date(start + 15000))
  assert.equal(rollups.find((one) => one.taken_at.getTime() === start).data.requests.count, 11)
})
