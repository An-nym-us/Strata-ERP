// Series resolution selection and SQL-side thinning: raw samples up to an hour, ten-second rollups up to two days,
// one-minute rollups up to ninety days, each staying within the page's point limit.
import assert from 'node:assert/strict'
import test from 'node:test'

import { SERIES_POINT_LIMIT, SERIES_ROUTE_LIMIT } from '../src/series.mjs'
import { SQL_LIST_SERIES } from '../src/sql.mjs'
import { listSeries } from '../src/storage.mjs'

test('a one-hour raw window reads at most the page point limit with the range bucket width', async () => {
  const now = new Date('2026-01-02T00:00:00.000Z')
  const samples = Array.from({ length: 3600 }, (_, index) => ({
    taken_at: new Date(now.getTime() - ((3599 - index) * 1000)),
    data: { index },
  }))
  let readRows = 0
  let seen = null
  const pool = {
    query: async (statement, parameters) => {
      assert.equal(statement, SQL_LIST_SERIES)
      seen = { statement, parameters }
      const [, , , , limit] = parameters
      assert.equal(limit, SERIES_POINT_LIMIT)
      const rows = samples.slice(0, limit)
      readRows = rows.length
      return { rows }
    },
  }
  const points = await listSeries(pool, { source: 'erp-1', kind: 'strata', minutes: 60, now })
  assert.equal(readRows, SERIES_POINT_LIMIT)
  assert.equal(points.length, SERIES_POINT_LIMIT)
  assert.equal(points[0].taken_at, samples[0].taken_at.toISOString())
  assert.deepEqual(points[0].data, { index: 0 })
  assert.equal(seen.parameters[0], 'erp-1')
  assert.equal(seen.parameters[1], 'strata')
  assert.equal(seen.parameters[2].toISOString(), new Date(now.getTime() - (60 * 60 * 1000)).toISOString())
  assert.equal(seen.parameters[3], (60 * 60 * 1000) / SERIES_POINT_LIMIT)
  assert.equal(seen.parameters[5].toISOString(), now.toISOString())
  assert.match(seen.statement, /floor\s*\(\s*EXTRACT\s*\(\s*EPOCH\s+FROM\s+\(taken_at - \$3/iu)
  assert.match(seen.statement, /PARTITION BY bucket/iu)
  assert.match(seen.statement, /LIMIT\s+\$5/iu)
})

test('a 24-hour range reads 10-second rollup rows within the page point limit', async () => {
  const now = new Date('2026-01-02T00:00:00.000Z')
  const rows = Array.from({ length: SERIES_POINT_LIMIT }, (_, index) => ({
    taken_at: new Date(now.getTime() - ((SERIES_POINT_LIMIT - 1 - index) * 43000)),
    data: { index },
  }))
  let seen = null
  const pool = {
    query: async (statement, parameters) => {
      assert.equal(statement, SQL_LIST_SERIES)
      seen = { statement, parameters }
      return { rows }
    },
  }
  const points = await listSeries(pool, { source: 'erp-1', kind: 'strata', minutes: 1440, now })
  assert.equal(points.length, SERIES_POINT_LIMIT)
  assert.equal(points[0].taken_at, rows[0].taken_at.toISOString())
  assert.equal(seen.parameters[0], 'erp-1')
  assert.equal(seen.parameters[1], 'strata')
  assert.equal(seen.parameters[2].toISOString(), new Date(now.getTime() - (24 * 60 * 60 * 1000)).toISOString())
  assert.equal(seen.parameters[3], (24 * 60 * 60 * 1000) / SERIES_POINT_LIMIT)
  assert.equal(seen.parameters[4], SERIES_POINT_LIMIT)
  assert.equal(seen.parameters[5].toISOString(), now.toISOString())
  assert.equal(seen.parameters[6], 10)
  assert.match(seen.statement, /FROM monitor_rollup/iu)
  assert.match(seen.statement, /step_seconds = \$7/iu)
})

test('the range picks raw samples up to an hour, ten-second rollups up to two days and minute rollups beyond', async () => {
  const now = new Date('2026-01-01T00:15:00.000Z')
  await Promise.all([[1, 1], [15, 1], [60, 1], [61, 10], [360, 10], [1440, 10], [2880, 10], [2881, 60], [10080, 60], [43200, 60], [129600, 60]].map(async ([minutes, expectedSeconds]) => {
    let seen = null
    const pool = {
      query: async (statement, values) => {
        seen = { statement, values }
        return { rows: [] }
      },
    }
    assert.deepEqual(await listSeries(pool, { source: 'erp-1', kind: 'strata', minutes, now }), [])
    assert.equal(seen.values[0], 'erp-1')
    assert.equal(seen.values[1], 'strata')
    assert.equal(seen.values[2].toISOString(), new Date(now.getTime() - (minutes * 60 * 1000)).toISOString())
    assert.equal(seen.values[3], minutes * 30)
    assert.equal(seen.values[4], SERIES_POINT_LIMIT)
    assert.equal(seen.values[5].toISOString(), now.toISOString())
    assert.equal(seen.statement, SQL_LIST_SERIES)
    assert.deepEqual(seen.values.slice(6), [expectedSeconds, SERIES_ROUTE_LIMIT])
  }))
})
