// Variable-window rates: each report's counts divided by the time since that server's previous report.
import assert from 'node:assert/strict'
import test from 'node:test'

import { reportTiming, reportWindowSeconds, withReportRates } from '../src/rates.mjs'
import { makeStubStore, postReport, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'

test('the report window uses the sent_at difference, arrival time as fallback and null for a first report', () => {
  const report = sampleStrataReport()
  report.sent_at = '2026-01-01T00:00:11.000Z'
  assert.equal(reportWindowSeconds(null, report, new Date('2026-01-01T00:00:11.100Z')), null)
  const previous = reportTiming({ sent_at: '2026-01-01T00:00:08.500Z' }, new Date('2026-01-01T00:00:08.600Z'))
  assert.equal(reportWindowSeconds(previous, report, new Date('2026-01-01T00:00:11.100Z')), 2.5)
  const sameSecond = reportTiming({ sent_at: report.sent_at }, new Date('2026-01-01T00:00:10.000Z'))
  assert.equal(reportWindowSeconds(sameSecond, report, new Date('2026-01-01T00:00:11.000Z')), 1)
  const backwards = reportTiming({ sent_at: '2026-01-01T00:00:12.000Z' }, new Date('2026-01-01T00:00:10.000Z'))
  assert.equal(reportWindowSeconds(backwards, report, new Date('2026-01-01T00:00:11.000Z')), 1)
  assert.equal(reportWindowSeconds(sameSecond, report, new Date('2026-01-01T00:00:10.000Z')), null)
  assert.equal(reportWindowSeconds(sameSecond, { ...report, sent_at: 'not-a-time' }, new Date('2026-01-01T00:00:11.000Z')), 1)
})

test('withReportRates adds per-second rates only where requests exist and never assumes a window', () => {
  const report = sampleStrataReport()
  report.requests.count = 20
  report.requests.errors_4xx = 4
  report.requests.errors_5xx = 2
  const enriched = withReportRates(report, 2)
  assert.equal(enriched.requests.window_seconds, 2)
  assert.equal(enriched.requests.per_second, 10)
  assert.equal(enriched.requests.errors_4xx_per_second, 2)
  assert.equal(enriched.requests.errors_5xx_per_second, 1)
  assert.equal(report.requests.per_second, undefined)
  const first = withReportRates(report, null)
  assert.equal(first.requests.window_seconds, null)
  assert.equal(first.requests.per_second, null)
  assert.equal(first.requests.errors_4xx_per_second, null)
  assert.equal(withReportRates(report, 0).requests.per_second, null)
  const hostOnly = { format: 1, server: 'host-1', sent_at: '2026-01-01T00:00:00Z', host: report.host }
  assert.equal(withReportRates(hostOnly, 1), hostOnly)
})

test('accepted reports store rates from sent_at and fall back to arrival time when sent_at does not advance', async () => {
  let current = Date.parse('2026-01-01T00:00:01.200Z')
  const store = makeStubStore()
  const running = await startMonitorServer({ store, clock: () => new Date(current) })
  const send = async (sentAt, count, errors4xx = 1) => {
    const report = sampleStrataReport()
    report.sent_at = sentAt
    report.requests.count = count
    report.requests.errors_4xx = errors4xx
    return postReport(running.port, report)
  }
  try {
    assert.equal((await send('2026-01-01T00:00:01.000Z', 12)).status, 204)
    assert.equal(store.reports[0].data.requests.window_seconds, null)
    assert.equal(store.reports[0].data.requests.per_second, null)

    current = Date.parse('2026-01-01T00:00:02.200Z')
    assert.equal((await send('2026-01-01T00:00:02.000Z', 12, 2)).status, 204)
    assert.equal(store.reports[1].data.requests.window_seconds, 1)
    assert.equal(store.reports[1].data.requests.per_second, 12)
    assert.equal(store.reports[1].data.requests.errors_4xx_per_second, 2)
    assert.equal(store.reports[1].data.requests.errors_5xx_per_second, 0)

    current = Date.parse('2026-01-01T00:00:04.700Z')
    assert.equal((await send('2026-01-01T00:00:04.500Z', 25)).status, 204)
    assert.equal(store.reports[2].data.requests.window_seconds, 2.5)
    assert.equal(store.reports[2].data.requests.per_second, 10)

    current = Date.parse('2026-01-01T00:00:05.700Z')
    assert.equal((await send('2026-01-01T00:00:04.500Z', 7)).status, 204)
    assert.equal(store.reports[3].data.requests.window_seconds, 1)
    assert.equal(store.reports[3].data.requests.per_second, 7)
  } finally {
    await running.close()
  }
})
