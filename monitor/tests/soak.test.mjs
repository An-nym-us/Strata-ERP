// One-minute ingestion soak: twenty fake Strata servers report every second; the hub keeps every report, computes
// variable-window rates, writes correct rollups, answers every page meanwhile and turns them silent after 5 seconds.
import assert from 'node:assert/strict'
import { performance } from 'node:perf_hooks'
import test from 'node:test'

import { makeFakeReport, sendFakeReport } from '../fake-strata.mjs'
import { waitForSeconds } from '../src/command-line.mjs'
import { bucketStartMilliseconds } from '../src/rollup.mjs'
import { resolutionForMinutes } from '../src/series.mjs'
import { DEFAULT_SILENT_AFTER_SECONDS, summarizeSources } from '../src/sources.mjs'
import { startRollupLoop } from '../src/schedulers.mjs'
import { rollUpSamples } from '../src/storage.mjs'
import { createFakeHistory } from './support/fake-history.mjs'
import { rawRequest, startMonitorServer } from './support/helpers.mjs'
import { doTimes } from '../../client/tests/waiting.js'
import { inTurn, untilGiven } from '../../client/src/shared/in-turn.js'

// An in-memory history store with the same raw/rollup shape and liveness summarising as the PostgreSQL store.
function createSoakStore() {
  const raw = []
  const rollups = []
  const sources = new Map()
  const pool = createFakeHistory(raw, rollups)
  return {
    raw,
    rollups,
    rollUp: (now) => rollUpSamples(pool, now),
    async recordReport(name, data, now) {
      const takenAt = new Date(now)
      const source = sources.get(name)
      if (source) {
        source.last_seen = takenAt
      } else {
        sources.set(name, { name, kind: 'strata', first_seen: takenAt, last_seen: takenAt })
      }
      raw.push({ source: name, kind: 'strata', taken_at: takenAt, data })
    },
    async listOverview(now, silentAfterSeconds = DEFAULT_SILENT_AFTER_SECONDS) {
      const rows = [...sources.values()]
        .sort((left, right) => left.name.localeCompare(right.name))
        .map((source) => {
          let latest = null
          for (const sample of raw) {
            if (sample.source === source.name && sample.kind === source.kind && (latest === null || sample.taken_at >= latest.taken_at)) {
              latest = sample
            }
          }
          for (const row of rollups) {
            if (row.source === source.name && row.kind === source.kind && (latest === null || row.taken_at > latest.taken_at)) {
              latest = row
            }
          }
          return {
            name: source.name,
            kind: source.kind,
            first_seen: source.first_seen,
            last_seen: source.last_seen,
            latest_at: latest?.taken_at ?? null,
            latest_data: latest?.data ?? null,
          }
        })
      return summarizeSources(rows, now, silentAfterSeconds)
    },
    async listSeries({ source, kind, minutes, now }) {
      const stepSeconds = resolutionForMinutes(minutes)
      const nowMs = new Date(now).getTime()
      const cutoff = nowMs - (minutes * 60 * 1000)
      const rows = (stepSeconds === 1 ? raw : rollups.filter((row) => row.step_seconds === stepSeconds))
        .filter((row) => row.source === source && row.kind === kind && row.taken_at.getTime() >= cutoff && row.taken_at.getTime() <= nowMs)
        .sort((left, right) => left.taken_at - right.taken_at)
      return rows.map((row) => ({ taken_at: row.taken_at.toISOString(), data: row.data }))
    },
  }
}

// A small tolerance for comparing computed rates and weighted averages.
function closeTo(actual, expected, message = '') {
  assert.ok(Math.abs(actual - expected) < 1e-9, `${message}: ${actual} is not ${expected}`)
}

test(
  'twenty fake Strata servers report every second for a minute: rates and rollups right, nothing dropped, silent after 5 s, every page answer good',
  { timeout: 180000 },
  async (context) => {
    const rounds = Number(process.env.STRATA_MONITOR_SOAK_ROUNDS || 60)
    const serverCount = 20
    const servers = Array.from({ length: serverCount }, (_, index) => `strata-${String(index + 1).padStart(2, '0')}`)
    const keys = new Map(servers.map((name, index) => [name, `test-report-key-${String(index).padStart(2, '0')}-abcdefghijklmnopqrstuvwxyz`]))
    let stoppedAt = null // where the hub's clock stands still, once it does
    const clock = () => new Date(stoppedAt ?? Date.now())
    const store = createSoakStore()
    const running = await startMonitorServer({
      store,
      clock,
      reportKeys: keys,
      silentAfterSeconds: 5,
    })
    const errors = []
    const rollupLoop = startRollupLoop({
      store,
      clock,
      log: (message) => errors.push(message),
      intervalMs: 2000,
    })
    const ingestion = new AbortController() // aborted once every report is sent
    let probe = null
    const latencies = []
    try {
      const url = `http://127.0.0.1:${running.port}/report`
      const sent = new Map(servers.map((name) => [name, []]))
      probe = untilGiven(async () => {
        await inTurn(['/api/overview', '/api/series?source=strata-01&kind=strata&minutes=15', '/'], async (path) => {
          const began = performance.now()
          const answer = await rawRequest({ port: running.port, path })
          latencies.push({ path, elapsed: performance.now() - began, status: answer.status })
          assert.equal(answer.status, 200, `${path} answered ${answer.status}`)
        })
        await waitForSeconds(0.1)
        return ingestion.signal.aborted
      })
      const senders = servers.map(async (name) => {
        const startedAt = new Date()
        const key = keys.get(name)
        await doTimes(rounds, async (sequence) => {
          const sentAt = new Date()
          const report = makeFakeReport({ server: name, startedAt, sentAt, sequence })
          await sendFakeReport(url, report, key)
          sent.get(name).push({
            sent_at: report.sent_at,
            count: report.requests.count,
            errors_4xx: report.requests.errors_4xx,
            errors_5xx: report.requests.errors_5xx,
            sessions_open: report.sessions_open,
            cpu_percent: report.host.cpu_percent,
          })
          if (sequence + 1 < rounds) {
            await waitForSeconds(1)
          }
        })
      })
      const senderResults = await Promise.allSettled(senders)
      ingestion.abort()
      await probe
      await rollupLoop.stop()
      for (const result of senderResults) {
        assert.equal(result.status, 'fulfilled', result.status === 'rejected' ? String(result.reason) : '')
      }
      assert.deepEqual(errors, [])

      assert.equal(store.raw.length, serverCount * rounds)
      for (const name of servers) {
        const records = store.raw.filter((row) => row.source === name).sort((left, right) => left.taken_at - right.taken_at)
        assert.equal(records.length, rounds, name)
        const expectedReports = sent.get(name)
        assert.equal(expectedReports.length, rounds, name)
        for (let index = 0; index < rounds; index += 1) {
          const {data} = records[index]
          assert.equal(data.requests.count, expectedReports[index].count, `${name} report ${index}`)
          if (index === 0) {
            assert.equal(data.requests.window_seconds, null)
            assert.equal(data.requests.per_second, null)
            continue
          }
          const windowSeconds = (Date.parse(expectedReports[index].sent_at) - Date.parse(expectedReports[index - 1].sent_at)) / 1000
          const expectedWindow = windowSeconds
          assert.ok(expectedWindow > 0)
          closeTo(data.requests.window_seconds, expectedWindow, `${name} report ${index} window`)
          closeTo(data.requests.per_second, expectedReports[index].count / expectedWindow, `${name} report ${index} rate`)
          closeTo(data.requests.errors_4xx_per_second, expectedReports[index].errors_4xx / expectedWindow)
          closeTo(data.requests.errors_5xx_per_second, expectedReports[index].errors_5xx / expectedWindow)
        }
      }

      const finalNow = new Date(Date.now() + 15000)
      await store.rollUp(finalNow)
      const tenRollups = store.rollups.filter((row) => row.step_seconds === 10)
      assert.ok(tenRollups.length >= serverCount, `expected at least ${serverCount} ten-second rollups, got ${tenRollups.length}`)
      for (const name of servers) {
        const records = store.raw.filter((row) => row.source === name).sort((left, right) => left.taken_at - right.taken_at)
        const buckets = new Map()
        for (const record of records) {
          const bucket = bucketStartMilliseconds(record.taken_at.getTime(), 10)
          const list = buckets.get(bucket) ?? []
          list.push(record)
          buckets.set(bucket, list)
        }
        for (const [bucket, rows] of buckets) {
          const rolled = tenRollups.find((row) => row.source === name && row.taken_at.getTime() === bucket)
          assert.ok(rolled, `missing ten-second rollup for ${name} at ${bucket}`)
          const count = rows.reduce((sum, row) => sum + row.data.requests.count, 0)
          assert.equal(rolled.data.requests.count, count, `${name} rollup count`)
          const windows = rows.map((row) => row.data.requests.window_seconds).filter((value) => typeof value === 'number')
          const windowSeconds = windows.reduce((sum, value) => sum + value, 0)
          const ratedCount = rows
            .filter((row) => typeof row.data.requests.window_seconds === 'number' && row.data.requests.window_seconds > 0)
            .reduce((sum, row) => sum + row.data.requests.count, 0)
          if (windowSeconds > 0) {
            closeTo(rolled.data.requests.window_seconds, windowSeconds, `${name} rollup window`)
            closeTo(rolled.data.requests.per_second, ratedCount / windowSeconds, `${name} rollup rate`)
          } else {
            assert.equal(rolled.data.requests.window_seconds, null)
            assert.equal(rolled.data.requests.per_second, null)
          }
          closeTo(rolled.data.sessions_open, rows.reduce((sum, row) => sum + row.data.sessions_open, 0) / rows.length, `${name} rollup sessions`)
          closeTo(rolled.data.host.cpu_percent, rows.reduce((sum, row) => sum + row.data.host.cpu_percent, 0) / rows.length, `${name} rollup cpu`)
        }
      }
      for (const minuteRollup of store.rollups.filter((row) => row.step_seconds === 60)) {
        const start = minuteRollup.taken_at.getTime()
        const rows = store.raw.filter(
          (row) => row.source === minuteRollup.source && row.taken_at.getTime() >= start && row.taken_at.getTime() < start + 60000,
        )
        assert.equal(minuteRollup.data.requests.count, rows.reduce((sum, row) => sum + row.data.requests.count, 0), 'minute rollup count')
        const windows = rows.map((row) => row.data.requests.window_seconds).filter((value) => typeof value === 'number')
        const windowSeconds = windows.reduce((sum, value) => sum + value, 0)
        if (windowSeconds > 0) {
          const ratedCount = rows
            .filter((row) => typeof row.data.requests.window_seconds === 'number' && row.data.requests.window_seconds > 0)
            .reduce((sum, row) => sum + row.data.requests.count, 0)
          closeTo(minuteRollup.data.requests.per_second, ratedCount / windowSeconds, 'minute rollup rate')
        }
      }

      const seenAt = store.raw.map((row) => row.taken_at.getTime())
      const lastOf = (name) => Math.max(...store.raw.filter((row) => row.source === name).map((row) => row.taken_at.getTime()))
      await inTurn([[Math.min(...servers.map(lastOf)) + 5000, false], [Math.max(...seenAt) + 5001, true]], async ([moment, isSilent]) => {
        stoppedAt = moment
        const answer = await rawRequest({ port: running.port, path: '/api/overview' })
        assert.equal(answer.status, 200)
        const overview = JSON.parse(answer.body)
        assert.equal(overview.silent_after_seconds, 5)
        assert.equal(overview.sources.length, serverCount)
        for (const source of overview.sources) {
          assert.equal(source.state === 'silent', isSilent, `${source.name} ${moment - lastOf(source.name)} ms after its last report`)
        }
      })

      assert.ok(latencies.length >= 3, `expected probe answers during ingestion, got ${latencies.length}`)
      const slowest = Math.max(...latencies.map((entry) => entry.elapsed))
      context.diagnostic(`slowest page/API answer during ingestion: ${slowest.toFixed(1)} ms`) // said, not judged: a busy computer is no fault
      for (const entry of latencies) {
        assert.equal(entry.status, 200)
      }
    } finally {
      ingestion.abort()
      await probe?.catch(() => {})
      await rollupLoop.stop()
      await running.close()
    }
  },
)
