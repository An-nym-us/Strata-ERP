// Database size collection: the slow size sum runs only once per interval, frozen-xid age runs every report, and a
// failed size query keeps the last good value while reporting the error.
import assert from 'node:assert/strict'
import test from 'node:test'

import {
  DEFAULT_DATABASE_SIZE_INTERVAL_MS,
  SIZE_FAILED,
  createPostgresCollector,
} from '../src/postgres-collector.mjs'
import { startCollectorLoops } from '../src/schedulers.mjs'
import {
  SQL_PG_STAT_STATEMENTS_AVAILABLE,
  SQL_POSTGRES_ACTIVITY,
  SQL_POSTGRES_CHECKPOINTS_NEW,
  SQL_POSTGRES_DATABASE_SIZE,
  SQL_POSTGRES_DATABASE_STATS,
  SQL_POSTGRES_FROZEN_XID_AGE,
  SQL_POSTGRES_RECOVERY,
  SQL_POSTGRES_REPLICATION,
  SQL_POSTGRES_SERVER,
  SQL_POSTGRES_WAITING_LOCKS,
} from '../src/sql.mjs'
import { withDeadline } from './support/helpers.mjs'
import { inTurn } from '../../client/src/shared/in-turn.js'

const WATCH = { name: 'erp-db', host: 'localhost', port: 5432, database: 'postgres', user: 'monitor', password: 'test-password' }
const START = Date.parse('2026-01-01T00:00:00.000Z')

// Answers every collector statement from fixed rows, counting the age and size queries and letting a test change the
// size or make that one query fail.
function createFakeWatch() {
  const asked = { age: 0, size: 0 }
  const state = { sizeBytes: 5000, sizeFailure: null }
  const fixedRows = new Map([
    [SQL_POSTGRES_DATABASE_STATS, [{ commits: 10, rollbacks: 1, deadlocks: 0, temp_bytes: 4, conflicts: 0, blocks_hit: 8, blocks_read: 2 }]],
    [SQL_POSTGRES_ACTIVITY, [{ state: 'active', wait_event_type: 'none', connections: 2, idle_in_transaction: 0, oldest_transaction_seconds: 1, longest_statement_seconds: 2 }]],
    [SQL_POSTGRES_WAITING_LOCKS, [{ waiting_locks: 0 }]],
    [SQL_POSTGRES_RECOVERY, [{ in_recovery: false }]],
    [SQL_POSTGRES_REPLICATION, [{ replication_lag_seconds: 0 }]],
    [SQL_POSTGRES_SERVER, [{ server_version: '17.2', server_version_number: 170000, postmaster_start_time: new Date(START) }]],
    [SQL_POSTGRES_CHECKPOINTS_NEW, [{ checkpoints_timed: 1, checkpoints_requested: 2 }]],
    [SQL_PG_STAT_STATEMENTS_AVAILABLE, [{ statements_available: false }]],
  ])
  const queryable = {
    async query(statement) {
      if (statement === SQL_POSTGRES_FROZEN_XID_AGE) {
        asked.age += 1
        return { rows: [{ frozen_xid_age: 42 }] }
      }
      if (statement === SQL_POSTGRES_DATABASE_SIZE) {
        asked.size += 1
        if (state.sizeFailure) {
          throw state.sizeFailure
        }
        return { rows: [{ database_size_bytes: state.sizeBytes }] }
      }
      if (fixedRows.has(statement)) {
        return { rows: fixedRows.get(statement) }
      }
      throw new Error(`unexpected statement: ${statement}`)
    },
    async end() {},
  }
  return { queryable, asked, state }
}

test('database size is asked once per interval and frozen-xid age is asked on every report', async () => {
  assert.equal(DEFAULT_DATABASE_SIZE_INTERVAL_MS, 60000)
  const { queryable, asked, state } = createFakeWatch()
  let now = START
  const collect = createPostgresCollector({ queryable, clock: () => new Date(now) })

  const first = await collect()
  assert.equal(first.database_size_bytes, 5000)
  assert.equal(first.frozen_xid_age, 42)
  assert.equal(Object.hasOwn(first, 'collector_errors'), false)
  state.sizeBytes = 8000
  await inTurn([1000, 30000, 59999], async (offset) => {
    now = START + offset
    const inside = await collect()
    assert.equal(inside.database_size_bytes, 5000, `size at ${offset} ms`)
    assert.equal(inside.frozen_xid_age, 42)
  })
  assert.equal(asked.size, 1)
  assert.equal(asked.age, 4)

  now = START + 60000
  const due = await collect()
  assert.equal(due.database_size_bytes, 8000)
  assert.equal(due.frozen_xid_age, 42)
  assert.equal(asked.size, 2)
  assert.equal(asked.age, 5)

  now = START + 119999
  await collect()
  assert.equal(asked.size, 2)
  now = START + 120000
  state.sizeBytes = 9000
  await collect()
  assert.equal(asked.size, 3)
  assert.equal(asked.age, 7)
  now = START // the clock was set back
  await collect()
  await collect()
  assert.equal(asked.size, 4)
})

test('a configured database size interval controls when the size is asked again', async () => {
  const { queryable, asked } = createFakeWatch()
  let now = START
  const collect = createPostgresCollector({ queryable, clock: () => now, databaseSizeIntervalMs: 5000 })
  await collect()
  now = START + 4999
  await collect()
  assert.equal(asked.size, 1)
  now = START + 5000
  await collect()
  assert.equal(asked.size, 2)
  assert.equal(asked.age, 3)
})

test('a failed database size query keeps the last good value, reports the error and leaves the rest of the report intact', async () => {
  const { queryable, asked, state } = createFakeWatch()
  let now = START
  const noted = []
  const collect = createPostgresCollector({ queryable, clock: () => new Date(now), noteSizeFailure: (reason) => noted.push(reason) })
  const good = await collect()
  assert.equal(good.database_size_bytes, 5000)

  const timeoutMessage = 'PostgreSQL watch query timed out after 4000 ms'
  state.sizeFailure = new Error(timeoutMessage)
  now = START + 60000
  const failed = await collect()
  assert.equal(asked.size, 2)
  assert.equal(failed.database_size_bytes, 5000)
  assert.deepEqual(failed.collector_errors, { database_size: SIZE_FAILED })
  assert.equal(failed.commits, 10)
  assert.equal(failed.rollbacks, 1)
  assert.equal(failed.cache_hit_ratio, 0.8)
  assert.equal(failed.connections.by_state.active, 2)
  assert.equal(failed.waiting_locks, 0)
  assert.equal(failed.frozen_xid_age, 42)
  assert.equal(failed.in_recovery, false)
  assert.equal(failed.statements_available, false)

  now = START + 61000
  const remembered = await collect()
  assert.equal(asked.size, 2)
  assert.equal(remembered.database_size_bytes, 5000)
  assert.deepEqual(remembered.collector_errors, { database_size: SIZE_FAILED })
  assert.deepEqual(noted, [timeoutMessage]) // for the hub's log
  assert.equal(asked.age, 3)

  state.sizeFailure = null
  state.sizeBytes = 7500
  now = START + 120000
  const recovered = await collect()
  assert.equal(asked.size, 3)
  assert.equal(recovered.database_size_bytes, 7500)
  assert.equal(Object.hasOwn(recovered, 'collector_errors'), false)
  assert.equal(asked.age, 4)
})

test('a database size failure before any good value reports no size and the error without stopping the report', async () => {
  const { queryable, asked, state } = createFakeWatch()
  const collect = createPostgresCollector({ queryable, clock: () => new Date(START) })
  state.sizeFailure = new Error('permission denied for database "payroll" of user "ana"')
  const first = await collect()
  assert.equal(first.database_size_bytes, null)
  assert.deepEqual(first.collector_errors, { database_size: SIZE_FAILED })
  assert.doesNotMatch(JSON.stringify(first), /permission|payroll|ana/u)
  assert.equal(first.frozen_xid_age, 42)
  assert.equal(first.commits, 10)
  assert.equal(asked.size, 1)
  assert.equal(asked.age, 1)
})

test('a timed-out size query still stores the rest of the collector round with the error', async () => {
  const { queryable, asked } = createFakeWatch()
  const realQuery = queryable.query
  queryable.query = async (statement, values) => {
    if (statement === SQL_POSTGRES_DATABASE_SIZE) {
      asked.size += 1
      return new Promise(() => {})
    }
    return realQuery(statement, values)
  }
  let recorded
  const gotSample = new Promise((resolvePromise) => {
    recorded = resolvePromise
  })
  const said = []
  const loops = startCollectorLoops({
    watches: [WATCH],
    createPool: () => queryable,
    store: { recordWatchSample: async (_name, data) => recorded(data) },
    intervalMs: 5000,
    queryTimeoutMs: 20,
    stopTimeoutMs: 50,
    log: (line) => said.push(line),
  })
  try {
    const sample = await withDeadline(gotSample, 60000, 'the collector did not store a sample after a size timeout')
    assert.equal(asked.size, 1)
    assert.equal(asked.age, 1)
    assert.equal(sample.database_size_bytes, null)
    assert.deepEqual(sample.collector_errors, { database_size: SIZE_FAILED })
    assert.deepEqual(said, ['monitor: PostgreSQL watch "erp-db" could not read the size of the databases: PostgreSQL watch query timed out after 20 ms'])
    assert.equal(sample.commits, 10)
    assert.equal(sample.frozen_xid_age, 42)
  } finally {
    await loops.stop()
  }
})
