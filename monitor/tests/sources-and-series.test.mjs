// Source liveness boundaries, overview summation, series query validation and even point thinning.
import assert from 'node:assert/strict'
import test from 'node:test'

import { isValidSourceName } from '../src/names.mjs'
import { MAX_SERIES_MINUTES, RAW_SERIES_MAX_MINUTES, TEN_SECOND_SERIES_MAX_MINUTES, readSeriesParameters, resolutionForMinutes, thinEvenly } from '../src/series.mjs'
import { sourceLiveness, summarizeSources } from '../src/sources.mjs'

test('live becomes late after 2 seconds and silent after 5 seconds, strictly from an injected clock', () => {
  const heard = new Date('2026-01-01T00:00:00.000Z')
  const at = (milliseconds) => new Date(heard.getTime() + milliseconds)
  assert.deepEqual(sourceLiveness(heard, heard), { state: 'live', lastHeardSeconds: 0 })
  assert.equal(sourceLiveness(heard, at(2000)).state, 'live')
  assert.equal(sourceLiveness(heard, at(2001)).state, 'late')
  assert.equal(sourceLiveness(heard, at(5000)).state, 'late')
  assert.equal(sourceLiveness(heard, at(5001)).state, 'silent')
  assert.deepEqual(sourceLiveness(null, heard), { state: 'silent', lastHeardSeconds: null })
  assert.equal(sourceLiveness(at(5000), heard).state, 'live')
  assert.deepEqual(sourceLiveness(at(5001), heard), { state: 'silent', lastHeardSeconds: null }) // heard by a clock that was ahead
  assert.equal(sourceLiveness(heard, at(40000), 45).state, 'late')
  assert.equal(sourceLiveness(heard, at(45001), 45).state, 'silent')
  assert.equal(sourceLiveness(heard, at(7000)).lastHeardSeconds, 7)
})

test('overview rows carry state, last-heard seconds and latest numbers', () => {
  const now = new Date('2026-01-01T00:00:30.000Z')
  const rows = [
    {
      name: 'erp-1',
      kind: 'strata',
      first_seen: new Date('2026-01-01T00:00:00Z'),
      last_seen: new Date('2026-01-01T00:00:10Z'),
      latest_at: new Date('2026-01-01T00:00:10Z'),
      latest_data: { host: { cpu_percent: 12 } },
    },
    { name: 'never', kind: 'postgres', first_seen: now, last_seen: null, latest_at: null, latest_data: null },
  ]
  const overview = summarizeSources(rows, now, 30)
  assert.equal(overview[0].state, 'late')
  assert.equal(overview[0].last_heard_seconds, 20)
  assert.deepEqual(overview[0].latest, { host: { cpu_percent: 12 } })
  assert.equal(overview[0].first_seen, '2026-01-01T00:00:00.000Z')
  assert.equal(overview[1].state, 'silent')
  assert.equal(overview[1].last_heard_seconds, null)
  assert.equal(overview[1].last_seen, null)
})

test('series parameters accept only valid source, kind and 1..129600 whole minutes', () => {
  assert.deepEqual(readSeriesParameters(new URLSearchParams('source=erp-1&kind=strata&minutes=1')), { source: 'erp-1', kind: 'strata', minutes: 1 })
  assert.deepEqual(readSeriesParameters(new URLSearchParams('source=erp.db&kind=postgres&minutes=1440')), { source: 'erp.db', kind: 'postgres', minutes: 1440 })
  assert.deepEqual(readSeriesParameters(new URLSearchParams('source=erp-1&kind=strata&minutes=1441')), { source: 'erp-1', kind: 'strata', minutes: 1441 })
  assert.deepEqual(readSeriesParameters(new URLSearchParams(`source=erp-1&kind=strata&minutes=${MAX_SERIES_MINUTES}`)), { source: 'erp-1', kind: 'strata', minutes: MAX_SERIES_MINUTES })
  for (const minutes of ['0', '129601', '-1', '1.5', 'abc', '', '1e2']) {
    assert.throws(() => readSeriesParameters(new URLSearchParams(`source=erp-1&kind=strata&minutes=${minutes}`)), /minutes/u)
  }
  assert.throws(() => readSeriesParameters(new URLSearchParams('source=erp-1&kind=other&minutes=15')), /kind/u)
  assert.throws(() => readSeriesParameters(new URLSearchParams('source=bad/name&kind=strata&minutes=15')), /source/u)
  assert.throws(() => readSeriesParameters(new URLSearchParams('source=erp-1&kind=strata')), /minutes/u)
})

test('series resolution picks raw samples up to an hour, ten-second rollups up to two days and minute rollups beyond', () => {
  assert.equal(RAW_SERIES_MAX_MINUTES, 60)
  assert.equal(TEN_SECOND_SERIES_MAX_MINUTES, 2880)
  assert.equal(MAX_SERIES_MINUTES, 129600)
  for (const [minutes, expected] of [[1, 1], [15, 1], [60, 1], [61, 10], [360, 10], [1440, 10], [2880, 10], [2881, 60], [10080, 60], [43200, 60], [129600, 60]]) {
    assert.equal(resolutionForMinutes(minutes), expected, String(minutes))
  }
})

test('source names refuse dot-only segments that a URL would normalize away', () => {
  assert.equal(isValidSourceName('.'), false)
  assert.equal(isValidSourceName('..'), false)
  assert.equal(isValidSourceName('...'), true)
  assert.equal(isValidSourceName('.hidden'), true)
  assert.equal(isValidSourceName('erp.1'), true)
  assert.throws(() => readSeriesParameters(new URLSearchParams('source=.&kind=strata&minutes=15')), /source/u)
  assert.throws(() => readSeriesParameters(new URLSearchParams('source=..&kind=strata&minutes=15')), /source/u)
})

test('thinning keeps endpoints, spreads points evenly and never exceeds the limit', () => {
  assert.deepEqual(thinEvenly([]), [])
  const small = [1, 2, 3]
  const copy = thinEvenly(small)
  assert.deepEqual(copy, small)
  assert.notEqual(copy, small)
  const points = Array.from({ length: 5000 }, (_, index) => index)
  const thinned = thinEvenly(points, 2000)
  assert.equal(thinned.length, 2000)
  assert.equal(thinned[0], 0)
  assert.equal(thinned[thinned.length - 1], 4999)
  let widestGap = 0
  let narrowestGap = Infinity
  for (let index = 1; index < thinned.length; index += 1) {
    const gap = thinned[index] - thinned[index - 1]
    widestGap = Math.max(widestGap, gap)
    narrowestGap = Math.min(narrowestGap, gap)
  }
  assert.ok(narrowestGap >= 2 && widestGap <= 3)
  assert.deepEqual(thinEvenly([4, 5, 6], 1), [4])
  assert.equal(thinEvenly(points).length, 2000)
})
