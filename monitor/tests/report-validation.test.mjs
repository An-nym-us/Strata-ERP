// Report contract v1 edge tests: byte limits, strict shape and number checks, names/routes and rate limiting.
import assert from 'node:assert/strict'
import test from 'node:test'

import { REPORT_LIMIT_BYTES, REPORT_VERSION_LIMIT, reportValidationError } from '../src/report.mjs'
import { TEST_KEY, makeStubStore, missingSecurityHeaders, postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'

// Returns a fresh valid report for one edge-case mutation.
function validReport() {
  return structuredClone(sampleStrataReport())
}

test('a good report returns 204 with security headers and is stored once', async () => {
  const running = await startMonitorServer({ store: makeStubStore(), clock: () => new Date('2026-01-01T00:00:10Z') })
  try {
    const answer = await postReport(running.port, validReport())
    assert.equal(answer.status, 204)
    assert.equal(answer.body, '')
    assert.deepEqual(missingSecurityHeaders(answer.headers), [])
    assert.equal(running.store.reports.length, 1)
    assert.equal(running.store.reports[0].name, 'erp-1')
  } finally {
    await running.close()
  }
})

test('exactly 64 KiB is accepted and one byte more is rejected as 400', async () => {
  const running = await startMonitorServer({ store: makeStubStore(), clock: () => new Date('2026-01-01T00:00:10Z') })
  try {
    const base = JSON.stringify({ ...validReport(), server: 'size-ok' })
    const exact = `${base}${' '.repeat(REPORT_LIMIT_BYTES - Buffer.byteLength(base))}`
    const exactAnswer = await rawRequest({
      port: running.port,
      method: 'POST',
      path: '/report',
      headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${TEST_KEY}` },
      body: exact,
    })
    assert.equal(Buffer.byteLength(exact), REPORT_LIMIT_BYTES)
    assert.equal(exactAnswer.status, 204)
    assert.deepEqual(missingSecurityHeaders(exactAnswer.headers), [])

    const tooLargeBase = JSON.stringify({ ...validReport(), server: 'size-too-large' })
    const tooLarge = `${tooLargeBase}${' '.repeat(REPORT_LIMIT_BYTES + 1 - Buffer.byteLength(tooLargeBase))}`
    const tooLargeAnswer = await rawRequest({
      port: running.port,
      method: 'POST',
      path: '/report',
      headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${TEST_KEY}` },
      body: tooLarge,
    })
    assert.equal(Buffer.byteLength(tooLarge), REPORT_LIMIT_BYTES + 1)
    assert.equal(tooLargeAnswer.status, 400)
    assert.deepEqual(missingSecurityHeaders(tooLargeAnswer.headers), [])

    const multiMegabyteAnswer = await rawRequest({
      port: running.port,
      method: 'POST',
      path: '/report',
      headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${TEST_KEY}` },
      body: 'x'.repeat(1024 * 1024),
    })
    assert.equal(multiMegabyteAnswer.status, 400)
    assert.deepEqual(missingSecurityHeaders(multiMegabyteAnswer.headers), [])
    assert.equal(running.store.reports.length, 1)
  } finally {
    await running.close()
  }
})

test('unknown keys at depth 3 and missing required keys are rejected', async () => {
  const deepUnknown = validReport()
  deepUnknown.requests.by_route[0].extra = 'not allowed'
  assert.match(reportValidationError(deepUnknown), /unknown key "extra"/u)

  const missing = validReport()
  delete missing.sent_at
  assert.match(reportValidationError(missing), /sent_at is required/u)

  const missingHostField = validReport()
  delete missingHostField.host.disk_total_bytes
  assert.match(reportValidationError(missingHostField), /disk_total_bytes is required/u)

  const unknownTop = validReport()
  unknownTop.extra = true
  assert.match(reportValidationError(unknownTop), /unknown key "extra"/u)

  const running = await startMonitorServer({ store: makeStubStore() })
  try {
    const invalid = await postReport(running.port, deepUnknown)
    assert.equal(invalid.status, 400)
    assert.deepEqual(missingSecurityHeaders(invalid.headers), [])
    const notJson = await rawRequest({ port: running.port, method: 'POST', path: '/report', headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${TEST_KEY}` }, body: 'not json' })
    assert.equal(notJson.status, 400)
    assert.equal(running.store.reports.length, 0)
  } finally {
    await running.close()
  }
})

test('nonfinite and negative numbers are rejected, including NaN text and 1e999', () => {
  const negative = validReport()
  negative.host.cpu_percent = -1
  assert.match(reportValidationError(negative), /must not be negative/u)

  const negativeNested = validReport()
  negativeNested.jobs.failed = -1
  assert.match(reportValidationError(negativeNested), /jobs\.failed must not be negative/u)

  const nanString = validReport()
  nanString.requests.count = 'NaN'
  assert.match(reportValidationError(nanString), /requests\.count must be a number/u)

  const nanValue = validReport()
  nanValue.host.cpu_percent = Number.NaN
  assert.match(reportValidationError(nanValue), /must be finite/u)

  const hugeText = JSON.stringify(validReport()).replace('"sessions_open":5', '"sessions_open":1e999')
  const huge = JSON.parse(hugeText)
  assert.equal(huge.sessions_open, Infinity)
  assert.match(reportValidationError(huge), /sessions_open must be finite/u)

  const wrongFormat = validReport()
  wrongFormat.format = 2
  assert.match(reportValidationError(wrongFormat), /format must be 1/u)

  const badTime = validReport()
  badTime.sent_at = 'not-a-time'
  assert.match(reportValidationError(badTime), /sent_at must be an ISO time/u)

  const offsetTime = validReport()
  offsetTime.sent_at = '2026-01-01t02:00:00+02:00'
  assert.equal(reportValidationError(offsetTime), null)
})

test('server names, route strings and by_route counts have exact bounds', () => {
  const longServer = validReport()
  longServer.server = 'a'.repeat(65)
  assert.match(reportValidationError(longServer), /server must be 1 to 64/u)
  longServer.server = 'a'.repeat(64)
  assert.equal(reportValidationError(longServer), null)
  longServer.server = 'bad/name'
  assert.match(reportValidationError(longServer), /server must be 1 to 64/u)
  for (const dotName of ['.', '..']) {
    longServer.server = dotName
    assert.match(reportValidationError(longServer), /server must be 1 to 64/u)
  }

  const routeLengths = validReport()
  for (const validRoute of ['a', 'a'.repeat(200), ' /path?q=1 ']) {
    routeLengths.requests.by_route[0].route = validRoute
    assert.equal(reportValidationError(routeLengths), null)
  }
  for (const badRoute of ['', 'a'.repeat(201), 'line\nbreak', 'caf\u00e9']) {
    routeLengths.requests.by_route[0].route = badRoute
    assert.match(reportValidationError(routeLengths), /route must be 1 to 200 printable ASCII/u)
  }

  const maxRoutes = validReport()
  const [oneRoute] = maxRoutes.requests.by_route
  maxRoutes.requests.by_route = Array.from({ length: 50 }, () => ({ ...oneRoute }))
  assert.equal(reportValidationError(maxRoutes), null)
  maxRoutes.requests.by_route.push({ ...oneRoute })
  assert.match(reportValidationError(maxRoutes), /at most 50 entries/u)
})

test('report version is bounded to 64 characters', async () => {
  const report = validReport()
  report.version = 'v'.repeat(REPORT_VERSION_LIMIT)
  assert.equal(reportValidationError(report), null)
  report.version = 'v'.repeat(REPORT_VERSION_LIMIT + 1)
  assert.match(reportValidationError(report), /version must have at most 64 characters/u)
  report.version = 7
  assert.match(reportValidationError(report), /version must be a string/u)
  delete report.version
  assert.equal(reportValidationError(report), null)

  const store = makeStubStore()
  const running = await startMonitorServer({ store, clock: () => new Date('2026-01-01T00:00:10Z') })
  try {
    const longVersion = validReport()
    longVersion.version = 'v'.repeat(REPORT_VERSION_LIMIT + 1)
    const answer = await postReport(running.port, longVersion)
    assert.equal(answer.status, 400)
    assert.match(answer.body, /version must have at most 64 characters/u)
    assert.deepEqual(missingSecurityHeaders(answer.headers), [])
    assert.equal(store.reports.length, 0)
  } finally {
    await running.close()
  }
})

test('version text with NUL or unpaired surrogates is refused as 400 before the limiter moves', async () => {
  const nulText = `1.0${String.fromCharCode(0)}x`
  const loneHigh = `1.${String.fromCharCode(0xd800)}`
  const loneLow = `1.${String.fromCharCode(0xdc00)}`
  for (const bad of [nulText, loneHigh, loneLow, String.fromCharCode(0xd800)]) {
    const report = validReport()
    report.version = bad
    assert.match(reportValidationError(report), /version must not contain NUL or unpaired surrogates/u)
  }
  const good = validReport()
  good.version = `1.0-${String.fromCodePoint(0x1f510)}-${String.fromCharCode(0xe9)}`
  assert.equal(reportValidationError(good), null)

  const store = makeStubStore()
  const running = await startMonitorServer({ store, clock: () => new Date('2026-01-01T00:00:10Z') })
  try {
    const nul = validReport()
    nul.version = nulText
    const answer = await postReport(running.port, nul)
    assert.equal(answer.status, 400)
    assert.match(answer.body, /version must not contain NUL or unpaired surrogates/u)
    assert.deepEqual(missingSecurityHeaders(answer.headers), [])
    const surrogate = validReport()
    surrogate.version = loneHigh
    assert.equal((await postReport(running.port, surrogate)).status, 400)
    assert.equal(store.reports.length, 0)
    assert.equal((await postReport(running.port, validReport())).status, 204)
    assert.equal(store.reports.length, 1)
  } finally {
    await running.close()
  }
})

test('rate limiting refuses a report within half a second but accepts one-second reports without dropping them', async () => {
  let current = Date.parse('2026-01-01T00:00:00Z')
  const store = makeStubStore()
  const running = await startMonitorServer({ store, clock: () => new Date(current) })
  try {
    assert.equal((await postReport(running.port, { ...validReport(), server: 'rate-a' })).status, 204)
    current += 499
    const limited = await postReport(running.port, { ...validReport(), server: 'rate-a' })
    assert.equal(limited.status, 429)
    assert.equal(limited.headers['retry-after'], '1')
    assert.equal((await postReport(running.port, { ...validReport(), server: 'rate-b' })).status, 204)
    assert.equal(store.reports.length, 2)
    current += 1
    assert.equal((await postReport(running.port, { ...validReport(), server: 'rate-a' })).status, 204)
    assert.equal(store.reports.length, 3)
    current += 1000
    assert.equal((await postReport(running.port, { ...validReport(), server: 'rate-a' })).status, 204)
    assert.equal(store.reports.length, 4)
  } finally {
    await running.close()
  }
})

test('two concurrent reports from one server cannot both pass the limiter while the first is being stored', async () => {
  let arrive
  const arrived = new Promise((resolvePromise) => {
    arrive = resolvePromise
  })
  let release
  const gate = new Promise((resolvePromise) => {
    release = resolvePromise
  })
  const store = makeStubStore({
    recordReport: async (name, data, now) => {
      store.reports.push({ name, data, now })
      arrive()
      await gate
    },
  })
  const running = await startMonitorServer({ store, clock: () => new Date('2026-01-01T00:00:10Z') })
  try {
    const first = postReport(running.port, { ...validReport(), server: 'same-server' })
    await arrived
    const second = await postReport(running.port, { ...validReport(), server: 'same-server' })
    assert.equal(second.status, 429)
    assert.equal(second.headers['retry-after'], '1')
    assert.equal(store.reports.length, 1)
    release()
    assert.equal((await first).status, 204)
    assert.equal(store.reports.length, 1)
  } finally {
    release()
    await running.close()
  }
})

test('a report whose storage fails does not reserve the server against the next report', async () => {
  let calls = 0
  const store = makeStubStore({
    recordReport: async (name, data, now) => {
      calls += 1
      store.reports.push({ name, data, now })
      if (calls === 1) {
        throw new Error('history unavailable')
      }
    },
  })
  const running = await startMonitorServer({ store, clock: () => new Date('2026-01-01T00:00:10Z') })
  try {
    assert.equal((await postReport(running.port, { ...validReport(), server: 'retry-1' })).status, 500)
    assert.equal((await postReport(running.port, { ...validReport(), server: 'retry-1' })).status, 204)
    assert.equal(calls, 2)
    assert.equal(store.reports.length, 2)
  } finally {
    await running.close()
  }
})

test('a body that is not UTF-8 is refused, not mended', async () => {
  const running = await startMonitorServer()
  try {
    const body = Buffer.from(JSON.stringify({ ...sampleStrataReport(), version: '1.0-?' }))
    body[body.indexOf('?')] = 0xff
    const answer = await rawRequest({ port: running.port, method: 'POST', path: '/report', headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${TEST_KEY}` }, body })
    assert.equal(answer.status, 400)
    assert.match(answer.body, /valid UTF-8/u)
    assert.equal(running.store.reports.length, 0)
  } finally {
    await running.close()
  }
})
