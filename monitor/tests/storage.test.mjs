// Retention across the three tiers, rollup scheduling and SQL-shape checks that do not need a live PostgreSQL server.
import assert from 'node:assert/strict'
import test from 'node:test'

import { COLLECT_INTERVAL_MS, startRetentionLoop, startRollupLoop } from '../src/schedulers.mjs'
import {
  DEFAULT_KEEP_DAYS,
  RETENTION_BATCH_SIZE,
  RETENTION_INTERVAL_MS,
  ROLLUP_INTERVAL_MS,
  SAMPLE_RETENTION_MS,
  TEN_SECOND_RETENTION_MS,
  pruneOldSamples,
} from '../src/storage.mjs'
import {
  SCHEMA_STATEMENTS,
  SQL_CREATE_ROLLUP_TABLE,
  SQL_CREATE_SAMPLE_INDEX,
  SQL_DELETE_OLD_ROLLUPS,
  SQL_DELETE_OLD_SAMPLES,
  SQL_LIST_LATEST_ROLLUPS,
  SQL_LIST_SOURCES,
  SQL_UPSERT_ROLLUP,
} from '../src/sql.mjs'

// Reads one retention call's tier from its statement and step parameter.
function tierOf(statement, parameters) {
  if (statement === SQL_DELETE_OLD_SAMPLES) {
    return 'raw'
  }
  return parameters[2] === 10 ? 'ten-second' : 'minute'
}

test('retention deletes each tier in at most 10,000-row batches with its own cutoff and keeps going until gone', async () => {
  const now = new Date('2026-02-01T00:00:00.000Z')
  const calls = []
  const remaining = new Map([
    ['raw', [10000, 3]],
    ['ten-second', [10000, 5]],
    ['minute', [7]],
  ])
  const pool = {
    query: async (statement, parameters) => {
      if (statement === SQL_LIST_LATEST_ROLLUPS) {
        return { rows: [] }
      }
      const tier = tierOf(statement, parameters)
      calls.push({ tier, statement, parameters })
      return { rowCount: remaining.get(tier).shift() }
    },
  }
  const removed = await pruneOldSamples(pool, now, 90)
  assert.equal(removed, 10000 + 3 + 10000 + 5 + 7)
  assert.deepEqual(calls.map((call) => call.tier), ['raw', 'raw', 'ten-second', 'ten-second', 'minute'])
  for (const call of calls) {
    assert.equal(call.parameters[1], RETENTION_BATCH_SIZE)
    assert.equal(call.parameters[1], 10000)
  }
  assert.equal(calls[0].statement, SQL_DELETE_OLD_SAMPLES)
  assert.equal(calls[0].parameters[0].getTime(), now.getTime() - SAMPLE_RETENTION_MS)
  assert.equal(SAMPLE_RETENTION_MS, 60 * 60 * 1000)
  assert.equal(calls[2].statement, SQL_DELETE_OLD_ROLLUPS)
  assert.equal(calls[2].parameters[0].getTime(), now.getTime() - TEN_SECOND_RETENTION_MS)
  assert.equal(TEN_SECOND_RETENTION_MS, 2 * 24 * 60 * 60 * 1000)
  assert.equal(calls[4].statement, SQL_DELETE_OLD_ROLLUPS)
  assert.equal(calls[4].parameters[0].getTime(), now.getTime() - (90 * 24 * 60 * 60 * 1000))
  assert.equal(calls[4].parameters[2], 60)
  assert.equal(DEFAULT_KEEP_DAYS, 90)
})

test('retention stops a tier after a short batch and still cleans the other tiers', async () => {
  const calls = []
  const pool = {
    query: async (statement, parameters) => {
      if (statement === SQL_LIST_LATEST_ROLLUPS) {
        return { rows: [] }
      }
      calls.push(tierOf(statement, parameters))
      return { rowCount: calls.length === 3 ? 17 : 0 }
    },
  }
  const removed = await pruneOldSamples(pool, new Date('2026-02-01T00:00:00Z'), 1)
  assert.equal(removed, 17)
  assert.deepEqual(calls, ['raw', 'ten-second', 'minute'])
  assert.match(SQL_DELETE_OLD_SAMPLES, /LIMIT\s+\$2/iu)
  assert.match(SQL_DELETE_OLD_ROLLUPS, /LIMIT\s+\$2/iu)
  assert.match(SQL_DELETE_OLD_ROLLUPS, /step_seconds = \$3/iu)
  assert.match(SQL_CREATE_SAMPLE_INDEX, /\(source,\s*kind,\s*taken_at\)/iu)
  assert.match(SQL_CREATE_ROLLUP_TABLE, /PRIMARY KEY \(source, kind, step_seconds, taken_at\)/iu)
  assert.match(SQL_UPSERT_ROLLUP, /ON CONFLICT \(source, kind, step_seconds, taken_at\)/iu)
  assert.match(SQL_UPSERT_ROLLUP, /IS DISTINCT FROM EXCLUDED\.data/iu)
  assert.match(SQL_LIST_SOURCES, /FROM monitor_source AS monitored_source/iu)
  assert.match(SQL_LIST_SOURCES, /monitor_rollup AS rollup/iu)
  assert.doesNotMatch(SQL_LIST_SOURCES, /(^|[^_\w])source\./iu)
  assert.ok(SCHEMA_STATEMENTS.includes(SQL_CREATE_ROLLUP_TABLE))
})

test('background schedules collect every 5 seconds by default, roll up every 2 seconds and prune hourly at startup', async () => {
  assert.equal(COLLECT_INTERVAL_MS, 5000)
  assert.equal(RETENTION_INTERVAL_MS, 60 * 60 * 1000)
  assert.equal(ROLLUP_INTERVAL_MS, 2000)
  let signalPrune
  const pruned = new Promise((resolvePromise) => {
    signalPrune = resolvePromise
  })
  let receivedPrune
  const retention = startRetentionLoop({
    store: {
      prune: async (now, keepDays) => {
        receivedPrune = { now, keepDays }
        signalPrune()
        return 0
      },
    },
    keepDays: 90,
    clock: () => new Date('2026-01-01T00:00:00.000Z'),
    log: () => {},
    intervalMs: 60000,
  })
  await pruned
  await retention.stop()
  assert.equal(receivedPrune.now.toISOString(), '2026-01-01T00:00:00.000Z')
  assert.equal(receivedPrune.keepDays, 90)

  let signalRollup
  const rolled = new Promise((resolvePromise) => {
    signalRollup = resolvePromise
  })
  let receivedRollup
  const rollups = startRollupLoop({
    store: {
      rollUp: async (now) => {
        receivedRollup = now
        signalRollup()
        return { tenSecondBuckets: 0, minuteBuckets: 0 }
      },
    },
    clock: () => new Date('2026-01-01T00:00:00.000Z'),
    log: () => {},
    intervalMs: 60000,
  })
  await rolled
  await rollups.stop()
  assert.equal(receivedRollup.toISOString(), '2026-01-01T00:00:00.000Z')
})
