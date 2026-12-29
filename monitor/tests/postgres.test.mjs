// Optional PostgreSQL integration: an owned temporary server, one collector round and one stored report.
import assert from 'node:assert/strict'
import test from 'node:test'

import pg from 'pg'

import { createHistoryPools } from '../src/database.mjs'
import { collectPostgresSample } from '../src/postgres-collector.mjs'
import { SERIES_POINT_LIMIT, SERIES_ROUTE_LIMIT } from '../src/series.mjs'
import { createMonitorStore } from '../src/storage.mjs'
import { sampleStrataReport } from './support/helpers.mjs'
import { NEEDS_POSTGRES, startTemporaryPostgres } from './support/postgres.mjs'
import { inTurn } from '../../client/src/shared/in-turn.js'

const { Pool } = pg
const WATCH_PASSWORD = 'monitor-login-test-password'

// Creates the optional extension only when the temporary server preloaded its library.
async function enableStatements(admin, preloaded) {
  if (!preloaded) {
    return false
  }
  try {
    await admin.query('CREATE EXTENSION IF NOT EXISTS pg_stat_statements')
    return true
  } catch {
    return false
  }
}

// Creates utility statements with a unique test secret and one permitted SELECT for rule (b) to filter.
async function addStatementCases(admin) {
  await admin.query("CREATE ROLE monitor_leak_target LOGIN PASSWORD 'initial-test-password'")
  await admin.query("ALTER ROLE monitor_leak_target PASSWORD 'hunter2'")
  await admin.query("CREATE ROLE monitor_second_target LOGIN PASSWORD 'hunter2'")
  await admin.query('SELECT 1 AS monitor_integration_probe')
}

// Checks that collected pg_stat_statements text obeys the permit-list and never carries the utility literal.
function checkStatements(sample) {
  assert.equal(sample.statements_available, true)
  assert.ok(sample.statements.length > 0)
  for (const statement of sample.statements) {
    assert.match(statement.text, /^(SELECT|INSERT|UPDATE|DELETE|WITH)/iu)
    assert.ok(statement.text.length <= 300)
    assert.ok(Number.isFinite(statement.total_time_ms))
  }
  const serialized = JSON.stringify(sample)
  assert.equal(serialized.includes('hunter2'), false)
  assert.equal(/alter\s+role/iu.test(serialized), false)
  assert.equal(/create\s+role/iu.test(serialized), false)
}

// Queries monitor_source and monitor_sample directly and checks the stored round-trip and cascade deletion.
async function verifyStoredRows(store, historyPool, now) {
  const sourceRows = (await historyPool.query('SELECT name, kind, first_seen, last_seen FROM monitor_source ORDER BY name')).rows
  assert.deepEqual(sourceRows.map((row) => [row.name, row.kind]), [['erp-1', 'strata'], ['erp-db', 'postgres']])
  for (const row of sourceRows) {
    assert.ok(row.first_seen instanceof Date)
    assert.ok(row.last_seen instanceof Date)
  }
  const sampleRows = (await historyPool.query('SELECT source, kind, taken_at, data FROM monitor_sample ORDER BY source, kind')).rows
  assert.equal(sampleRows.length, 2)
  const strataRow = sampleRows.find((row) => row.source === 'erp-1')
  assert.equal(strataRow.kind, 'strata')
  assert.equal(strataRow.data.host.disk_total_bytes, 9000)
  const databaseRow = sampleRows.find((row) => row.source === 'erp-db')
  assert.equal(databaseRow.kind, 'postgres')
  assert.equal(databaseRow.data.in_recovery, false)
  assert.ok(databaseRow.data.database_size_bytes > 0)
  assert.ok(databaseRow.data.frozen_xid_age >= 0)
  assert.equal(Object.hasOwn(databaseRow.data, 'collector_errors'), false)
  assert.ok(databaseRow.data.server.version.length > 0)
  assert.ok(databaseRow.data.cache_hit_ratio === null || typeof databaseRow.data.cache_hit_ratio === 'number')
  const overview = await store.listOverview(now, 30)
  assert.equal(overview.length, 2)
  for (const source of overview) {
    assert.equal(source.state, 'live')
    assert.ok(source.latest)
  }
  assert.equal(await store.deleteSource('erp-db'), true)
  const remaining = await historyPool.query("SELECT count(*)::integer AS count FROM monitor_sample WHERE source = 'erp-db'")
  assert.equal(remaining.rows[0].count, 0)
}

// Runs the hub's rollups and checks the stored rows: one ten-second and one one-minute rollup per source.
async function checkHubRollups(store, historyPool, now) {
  await store.rollUp(new Date(now.getTime() + 120000))
  assert.deepEqual(await store.rollUp(new Date(now.getTime() + 120000)), { tenSecondBuckets: 0, minuteBuckets: 0 }) // each once
  const result = await historyPool.query('SELECT source, kind, step_seconds, data FROM monitor_rollup ORDER BY source, kind, step_seconds')
  assert.equal(result.rows.length, 4)
  const strataTen = result.rows.find((row) => row.source === 'erp-1' && row.step_seconds === 10)
  assert.ok(strataTen)
  assert.equal(strataTen.kind, 'strata')
  assert.equal(strataTen.data.host.disk_total_bytes, 9000)
  assert.equal(strataTen.data.requests.count, 10)
  assert.equal(strataTen.data.requests.window_seconds, null)
  const postgresMinute = result.rows.find((row) => row.source === 'erp-db' && row.step_seconds === 60)
  assert.ok(postgresMinute)
  assert.equal(postgresMinute.kind, 'postgres')
  assert.equal(postgresMinute.data.in_recovery, false)
  assert.ok(postgresMinute.data.database_size_bytes > 0)
  assert.ok(postgresMinute.data.server.version.length > 0)
}

// Seeds one-hour raw and 24-hour ten-second and seven-day one-minute samples and checks each resolution stays bounded.
async function checkBoundedSeries(store, historyPool, now) {
  await historyPool.query("DELETE FROM monitor_rollup WHERE source = 'erp-1' AND kind = 'strata'")
  await historyPool.query(
    `INSERT INTO monitor_sample (source, kind, taken_at, data)
     SELECT 'erp-1', 'strata', $1::timestamptz - (sample_number * interval '1 second'), jsonb_build_object('index', sample_number)
     FROM generate_series(1, 3599) AS sample_number`,
    [now],
  )
  const rawPoints = await store.listSeries({ source: 'erp-1', kind: 'strata', minutes: 60, now })
  assert.equal(rawPoints.length, SERIES_POINT_LIMIT)
  assert.equal(rawPoints[0].taken_at, new Date(now.getTime() - (3599 * 1000)).toISOString())
  assert.equal(rawPoints[rawPoints.length - 1].taken_at, now.toISOString())
  for (let position = 1; position < rawPoints.length; position += 1) {
    assert.ok(Date.parse(rawPoints[position].taken_at) > Date.parse(rawPoints[position - 1].taken_at))
  }

  await historyPool.query("DELETE FROM monitor_rollup WHERE source = 'erp-1' AND kind = 'strata'")
  await historyPool.query(
    `INSERT INTO monitor_rollup (source, kind, step_seconds, taken_at, data)
     SELECT 'erp-1', 'strata', 10, $1::timestamptz - (sample_number * interval '10 seconds'), jsonb_build_object('index', sample_number)
     FROM generate_series(0, 8639) AS sample_number`,
    [now],
  )
  const dayPoints = await store.listSeries({ source: 'erp-1', kind: 'strata', minutes: 1440, now })
  assert.equal(dayPoints.length, SERIES_POINT_LIMIT)
  assert.equal(dayPoints[0].taken_at, new Date(now.getTime() - (86390 * 1000)).toISOString())
  for (let position = 1; position < dayPoints.length; position += 1) {
    assert.ok(Date.parse(dayPoints[position].taken_at) > Date.parse(dayPoints[position - 1].taken_at))
  }

  await historyPool.query("DELETE FROM monitor_rollup WHERE source = 'erp-1' AND kind = 'strata'")
  await historyPool.query(
    `INSERT INTO monitor_rollup (source, kind, step_seconds, taken_at, data)
     SELECT 'erp-1', 'strata', 60, $1::timestamptz - (sample_number * interval '1 minute'), jsonb_build_object('index', sample_number)
     FROM generate_series(0, 10079) AS sample_number`,
    [now],
  )
  const weekPoints = await store.listSeries({ source: 'erp-1', kind: 'strata', minutes: 10080, now })
  assert.equal(weekPoints.length, SERIES_POINT_LIMIT)
  assert.equal(weekPoints[0].taken_at, new Date(now.getTime() - (10079 * 60000)).toISOString())
  for (let position = 1; position < weekPoints.length; position += 1) {
    assert.ok(Date.parse(weekPoints[position].taken_at) > Date.parse(weekPoints[position - 1].taken_at))
  }
}

// Rows of a time when the hub's clock was ahead are neither shown as the latest nor keep the rolling up from going on.
async function checkClockAhead(store, historyPool, now) {
  const at = (seconds) => new Date(now.getTime() + (seconds * 1000))
  await historyPool.query('DELETE FROM monitor_sample')
  await historyPool.query('DELETE FROM monitor_rollup')
  const latest = async () => (await store.listOverview(now)).find((source) => source.name === 'erp-1').latest
  await inTurn([60, 10], async (step) => {
    await historyPool.query(
      `INSERT INTO monitor_rollup (source, kind, step_seconds, taken_at, data)
       VALUES ('erp-1', 'strata', $1, $2, '{"index": "ahead"}'), ('erp-1', 'strata', $1, $3, jsonb_build_object('index', $1::integer))`,
      [step, at(3600), at(-step * 2)],
    )
    assert.deepEqual(await latest(), { index: step })
  })
  await historyPool.query(
    `INSERT INTO monitor_sample (source, kind, taken_at, data) VALUES ('erp-1', 'strata', $1, '{"index": "ahead"}'), ('erp-1', 'strata', $2, '{"index": 1}')`,
    [at(3600), now],
  )
  assert.deepEqual(await latest(), { index: 1 })
  await historyPool.query(`UPDATE monitor_rollup SET taken_at = to_timestamp(floor(extract(epoch FROM $1::timestamptz) / 60) * 60 - 60) WHERE taken_at < $1`, [now])
  assert.ok((await store.rollUp(at(20))).tenSecondBuckets > 0)
  // Ten minutes before their time what lies ahead is removed, and that the source was heard then.
  const ahead = async () => (await historyPool.query(
    `SELECT (SELECT count(*)::integer FROM monitor_sample WHERE taken_at = $1) AS samples, (SELECT count(*)::integer FROM monitor_rollup WHERE taken_at = $1) AS rollups, (SELECT last_seen FROM monitor_source WHERE name = 'erp-1') AS seen`,
    [at(3600)],
  )).rows[0]
  await historyPool.query(`UPDATE monitor_source SET last_seen = $1 WHERE name = 'erp-1'`, [at(3600)])
  await store.rollUp(at(3000))
  assert.deepEqual(await ahead(), { samples: 1, rollups: 2, seen: at(3600) })
  await store.rollUp(at(3001))
  assert.deepEqual(await ahead(), { samples: 0, rollups: 0, seen: null })
  await historyPool.query('DELETE FROM monitor_sample')
  await historyPool.query('DELETE FROM monitor_rollup')
}

// A series holds of each point's routes only the busiest of the window, with what is drawn of them, and no statements.
async function checkSeriesContents(store, historyPool, now) {
  const route = (number, count) => ({ route: `GET /${number}`, count, p50_ms: 1, p95_ms: number, p99_ms: 3 })
  const all = Array.from({ length: SERIES_ROUTE_LIMIT + 2 }, (_, number) => route(number, 10 + number))
  const samples = [
    { sessions_open: 4, requests: { count: 1, by_route: all } },
    { requests: { count: 2, by_route: [route(0, 1000), route(3, 1)] } }, // makes the first the busiest of all
    { requests: { count: 3, by_route: [route(1, 1)] } }, // none of the busiest
    { requests: { count: 4 } },
    { requests: { count: 5, by_route: 'odd' }, statements: [{ text: 'SELECT 1' }], collector_errors: { database_size: 'x' } },
  ]
  const drawn = (number, count) => ({ route: `GET /${number}`, count, p95_ms: number })
  const expected = [
    { sessions_open: 4, requests: { count: 1, by_route: [0, 3, 4, 5, 6, 7, 8, 9].map((number) => drawn(number, 10 + number)) } },
    { requests: { count: 2, by_route: [drawn(0, 1000), drawn(3, 1)] } },
    { requests: { count: 3, by_route: [] } },
    { requests: { count: 4 } },
    { requests: { count: 5, by_route: 'odd' } },
  ]
  await inTurn([[60, 'monitor_sample', '', ''], [1440, 'monitor_rollup', ', step_seconds', ', 10']], async ([minutes, table, columns, values]) => {
    await historyPool.query(`DELETE FROM ${table}`)
    await inTurn(samples.entries(), async ([index, data]) => {
      await historyPool.query(
        `INSERT INTO ${table} (source, kind, taken_at, data${columns}) VALUES ('erp-1', 'strata', $1, $2${values})`,
        [new Date(now.getTime() - ((samples.length - index) * 60000)), JSON.stringify(data)],
      )
    })
    const points = await store.listSeries({ source: 'erp-1', kind: 'strata', minutes, now })
    assert.deepEqual(points.map((point) => point.data), expected, table)
    await historyPool.query(`DELETE FROM ${table}`)
  })
}

// A source with more bytes of one-minute rollups than it may keep loses its oldest, in the hour that is its own, and no
// other source or step does.
async function checkSizePruning(store, historyPool) {
  await historyPool.query('DELETE FROM monitor_rollup')
  await historyPool.query(`INSERT INTO monitor_source (name, kind, first_seen) VALUES ('erp-0', 'strata', now()), ('erp-9', 'strata', now())`)
  const midnight = Date.UTC(2026, 0, 1)
  await historyPool.query(
    `INSERT INTO monitor_rollup (source, kind, step_seconds, taken_at, data)
     SELECT source, 'strata', step, $1::timestamptz - (number * interval '1 minute'), jsonb_build_object('text', (SELECT string_agg(md5(random()::text || part), '') FROM generate_series(1, 320) AS part WHERE number > 0))
     FROM unnest(ARRAY['erp-0', 'erp-9']) AS source, unnest(ARRAY[10, 60]) AS step, generate_series(1, 200) AS number`,
    [new Date(midnight)],
  )
  const kept = async () => (await historyPool.query('SELECT source, step_seconds, count(*)::integer AS count, max(taken_at) AS newest FROM monitor_rollup GROUP BY source, step_seconds ORDER BY source, step_seconds')).rows
  await store.prune(new Date(midnight + (5 * 3600 * 1000)), 90, 1) // no source's hour
  assert.deepEqual((await kept()).map((row) => row.count), [200, 200, 200, 200])
  await store.prune(new Date(midnight), 90, 1) // the first source's
  const rows = await kept()
  assert.deepEqual([rows[0].count, rows[2].count, rows[3].count], [200, 200, 200])
  assert.ok(rows[1].count >= 90 && rows[1].count < 100, `${rows[1].count} of about 10 kB in 1 MB`)
  assert.equal(rows[1].newest.getTime(), midnight - 60000)
  await historyPool.query(`DELETE FROM monitor_source WHERE name IN ('erp-0', 'erp-9')`)
  await historyPool.query(`INSERT INTO monitor_rollup (source, kind, step_seconds, taken_at, data) SELECT 'erp-1', 'strata', step, now(), '{}' FROM unnest(ARRAY[10, 60]) AS step`)
}

// Prunes each tier after its own retention and checks the other tiers survive.
async function checkTieredPruning(store, historyPool, now) {
  const countOf = async (table, where = 'TRUE') =>
    (await historyPool.query(`SELECT count(*)::integer AS count FROM ${table} WHERE ${where}`)).rows[0].count
  await store.prune(new Date(now.getTime() + (2 * 60 * 60 * 1000)), 90)
  assert.equal(await countOf('monitor_sample'), 0)
  assert.ok((await countOf('monitor_rollup')) > 0)
  await store.prune(new Date(now.getTime() + (3 * 24 * 60 * 60 * 1000)), 90)
  assert.equal(await countOf('monitor_rollup', 'step_seconds = 10'), 0)
  assert.ok((await countOf('monitor_rollup', 'step_seconds = 60')) > 0)
  await store.prune(new Date(now.getTime() + (91 * 24 * 60 * 60 * 1000)), 90)
  assert.equal(await countOf('monitor_rollup'), 0)
}

test('PostgreSQL collector round, login rights and stored report on an owned server', NEEDS_POSTGRES, async () => {
  const server = await startTemporaryPostgres()
  const { port } = server
  const pools = []
  try {
    const admin = new Pool({ host: '127.0.0.1', port, user: 'postgres', database: 'postgres' })
    pools.push(admin)
    await admin.query(`CREATE ROLE monitor_login LOGIN PASSWORD '${WATCH_PASSWORD}'`)
    await admin.query('GRANT pg_monitor TO monitor_login')
    await admin.query('ALTER ROLE monitor_login SET default_transaction_read_only = on')
    await admin.query('CREATE DATABASE strata_monitor')
    const statementsActive = await enableStatements(admin, server.statementsPreloaded)
    if (statementsActive) {
      await addStatementCases(admin)
    }

    const history = createHistoryPools({ dbHost: '127.0.0.1', dbPort: port, dbUser: 'postgres', dbName: 'strata_monitor', dbPassword: '' })
    pools.push(...Object.values(history))
    const historyPool = history.upkeep
    const store = createMonitorStore(history)
    await store.initialize()
    const watchPool = new Pool({ host: '127.0.0.1', port, user: 'monitor_login', password: WATCH_PASSWORD, database: 'postgres', max: 1 })
    pools.push(watchPool)
    const membership = await watchPool.query("SELECT pg_has_role(current_user, 'pg_monitor', 'member') AS member")
    assert.equal(membership.rows[0].member, true)
    const readOnly = await watchPool.query('SHOW transaction_read_only')
    assert.equal(readOnly.rows[0].transaction_read_only, 'on')

    const now = new Date()
    await store.registerWatch('erp-db', now)
    const sample = await collectPostgresSample(watchPool)
    if (statementsActive) {
      checkStatements(sample)
    }
    await store.recordWatchSample('erp-db', sample, now)
    const report = sampleStrataReport()
    report.sent_at = now.toISOString()
    await store.recordReport('erp-1', report, now)
    await checkHubRollups(store, historyPool, now)
    await verifyStoredRows(store, historyPool, now)
    await checkBoundedSeries(store, historyPool, now)
    await checkSeriesContents(store, historyPool, now)
    await checkClockAhead(store, historyPool, now)
    await checkSizePruning(store, historyPool)
    await checkTieredPruning(store, historyPool, now)
  } finally {
    await Promise.allSettled(pools.map((pool) => pool.end()))
    server.stop()
  }
})
