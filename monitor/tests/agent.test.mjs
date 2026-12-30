// Host metric helpers, the agent's host-only report, and fake Strata reports against contract v1.
import assert from 'node:assert/strict'
import os from 'node:os'
import test from 'node:test'

import { DEFAULT_AGENT_INTERVAL_SECONDS, buildAgentReport, cpuPercentBetween, normalizedServerName, readHostSnapshot, sendAgentReport, totalCpuTimes } from '../agent.mjs'
import { DEFAULT_FAKE_INTERVAL_SECONDS, makeFakeReport, sendFakeReport } from '../fake-strata.mjs'
import { reportValidationError } from '../src/report.mjs'
import { TEST_KEY, makeStubStore, startMonitorServer } from './support/helpers.mjs'

test('CPU totals and percentage deltas work from os.cpus-shaped times', () => {
  const cpus = [{ times: { user: 10, nice: 2, sys: 3, idle: 80, irq: 5 } }]
  assert.deepEqual(totalCpuTimes(cpus), { idle: 80, total: 100 })
  assert.equal(cpuPercentBetween({ idle: 100, total: 200 }, { idle: 150, total: 300 }), 50)
  assert.equal(cpuPercentBetween({ idle: 100, total: 200 }, { idle: 200, total: 300 }), 0)
  assert.equal(cpuPercentBetween({ idle: 100, total: 200 }, { idle: 100, total: 300 }), 100)
  assert.equal(cpuPercentBetween({ idle: 100, total: 200 }, { idle: 100, total: 200 }), 0)
})

test('fake Strata and the host agent default to one report a second', () => {
  assert.equal(DEFAULT_FAKE_INTERVAL_SECONDS, 1)
  assert.equal(DEFAULT_AGENT_INTERVAL_SECONDS, 1)
})

test('server names are cleaned to the report contract and bounded to 64 characters', () => {
  assert.equal(normalizedServerName('erp-1.example'), 'erp-1.example')
  assert.equal(normalizedServerName('my host!'), 'my-host-')
  assert.equal(normalizedServerName('a\u{1f600}é'), 'a---') // as it was always written: a source keeps its name
  assert.equal(normalizedServerName(''), 'host-agent')
  assert.equal(normalizedServerName('a'.repeat(80)).length, 64)
})

test('the agent reads os and statfs and sends only required report parts plus host', async () => {
  const cpus = os.cpus()
  const host = await readHostSnapshot({ previousCpus: cpus, currentCpus: cpus, filesystemPath: process.cwd() })
  assert.equal(host.cpu_percent, 0)
  assert.ok(host.memory_total_bytes > 0)
  assert.ok(host.disk_total_bytes > 0)
  assert.ok(host.disk_free_bytes >= 0 && host.disk_free_bytes <= host.disk_total_bytes)
  const report = buildAgentReport({ server: 'host-1', host, sentAt: new Date('2026-01-01T00:00:00Z') })
  assert.deepEqual(Object.keys(report).sort(), ['format', 'host', 'sent_at', 'server'])
  assert.equal(reportValidationError(report), null)
})

test('fake Strata reports satisfy contract v1 at several sequence points', () => {
  const startedAt = new Date('2026-01-01T00:00:00Z')
  for (let sequence = 0; sequence < 18; sequence += 1) {
    const report = makeFakeReport({
      server: 'erp-1',
      startedAt,
      sentAt: new Date(startedAt.getTime() + (sequence * 1000)),
      sequence,
    })
    assert.equal(reportValidationError(report), null, `sequence ${sequence}`)
    const routeTotal = report.requests.by_route.reduce((sum, route) => sum + route.count, 0)
    assert.equal(report.requests.count, routeTotal)
    assert.ok(report.requests.errors_4xx <= report.requests.count)
    assert.ok(report.host.cpu_percent >= 0 && report.host.cpu_percent <= 100)
    assert.ok(report.host.disk_free_bytes <= report.host.disk_total_bytes)
    assert.ok(report.requests.by_route.length <= 50)
  }
})

test('fake Strata reports carry changing sessions, job counts and database pool readings', () => {
  const startedAt = new Date('2026-01-01T00:00:00Z')
  const reports = Array.from({ length: 18 }, (_, sequence) =>
    makeFakeReport({
      server: 'erp-1',
      startedAt,
      sentAt: new Date(startedAt.getTime() + (sequence * 1000)),
      sequence,
    }),
  )
  for (const report of reports) {
    assert.ok(Number.isFinite(report.sessions_open) && report.sessions_open >= 0)
    assert.deepEqual(Object.keys(report.jobs).sort(), ['failed', 'queued', 'running'])
    assert.ok(Object.values(report.jobs).every((value) => Number.isFinite(value) && value >= 0))
    assert.deepEqual(Object.keys(report.database).sort(), ['pool_in_use', 'pool_size', 'wait_ms_p95'])
    assert.ok(Object.values(report.database).every((value) => Number.isFinite(value) && value >= 0))
    assert.ok(report.database.pool_in_use <= report.database.pool_size)
  }
  assert.ok(new Set(reports.map((report) => report.sessions_open)).size > 1)
  assert.ok(new Set(reports.map((report) => report.jobs.queued)).size > 1)
  assert.ok(new Set(reports.map((report) => report.jobs.failed)).size > 1)
  assert.ok(new Set(reports.map((report) => report.database.pool_in_use)).size > 1)
  assert.ok(new Set(reports.map((report) => report.database.wait_ms_p95)).size > 1)
})

test('agent and fake Strata senders are both accepted by the monitor report endpoint', async () => {
  const store = makeStubStore()
  const running = await startMonitorServer({ store, clock: () => new Date('2026-01-01T00:00:10Z') })
  try {
    const cpus = os.cpus()
    const host = await readHostSnapshot({ previousCpus: cpus, currentCpus: cpus, filesystemPath: process.cwd() })
    const url = `http://127.0.0.1:${running.port}/report`
    await sendAgentReport(url, buildAgentReport({ server: 'host-1', host, sentAt: new Date('2026-01-01T00:00:10Z') }), TEST_KEY)
    await sendFakeReport(url, makeFakeReport({ server: 'erp-1', startedAt: new Date('2026-01-01T00:00:00Z'), sentAt: new Date('2026-01-01T00:00:10Z'), sequence: 0 }), TEST_KEY)
    assert.deepEqual(store.reports.map((entry) => entry.name), ['host-1', 'erp-1'])
    assert.equal(store.reports[0].data.host.memory_total_bytes > 0, true)
    assert.equal(store.reports[1].data.requests.count > 0, true)
  } finally {
    await running.close()
  }
})
