// Shared test helpers: a stub store, an in-process monitor server, raw HTTP requests, a child script runner and a valid sample report.
import { spawn } from 'node:child_process'
import { request as httpRequest } from 'node:http'

import { createMonitorHttpServer } from '../../src/http-server.mjs'

// How long a test waits for what must come: long enough for a computer that is busy with everything else.
const PATIENCE_MS = 120 * 1000

export const EXPECTED_SECURITY_HEADERS = {
  'content-security-policy': "default-src 'self'; frame-ancestors 'none'",
  'x-content-type-options': 'nosniff',
  'referrer-policy': 'no-referrer',
}

// Lists any required security header that is missing or has the wrong value.
export function missingSecurityHeaders(headers) {
  return Object.entries(EXPECTED_SECURITY_HEADERS)
    .filter(([name, value]) => headers[name] !== value)
    .map(([name]) => name)
}

// A valid contract version 1 report with optional sections present for edge tests to change.
export function sampleStrataReport() {
  return {
    format: 1,
    server: 'erp-1',
    version: '0.1.0',
    started_at: '2026-01-01T00:00:00.000Z',
    sent_at: '2026-01-01T00:00:10.000Z',
    host: {
      cpu_percent: 12.5,
      memory_used_bytes: 1000,
      memory_total_bytes: 4000,
      disk_free_bytes: 5000,
      disk_total_bytes: 9000,
    },
    requests: {
      count: 10,
      errors_4xx: 1,
      errors_5xx: 0,
      by_route: [{ route: '/web/dataset/call_kw', count: 10, p50_ms: 10, p95_ms: 50, p99_ms: 80 }],
    },
    sessions_open: 5,
    jobs: { queued: 1, running: 2, failed: 0 },
    database: { pool_in_use: 3, pool_size: 10, wait_ms_p95: 2 },
  }
}

// Builds an in-memory store whose recorded reports and deletions tests can inspect.
export function makeStubStore(overrides = {}) {
  const reports = []
  const deleted = []
  return {
    reports,
    deleted,
    recordReport: async (name, data, now) => {
      reports.push({ name, data, now })
    },
    listOverview: async () => [],
    listSeries: async () => [],
    deleteSource: async (name) => {
      deleted.push(name)
      return true
    },
    ...overrides,
  }
}

// The report key of the servers these tests report as, unless a test gives its own reportKeys.
export const TEST_KEY = 'test-report-key-0123456789-abcdefghijklmnop'
export const TEST_REPORT_KEYS = new Map(['erp-1', 'host-1', 'rate-a', 'rate-b', 'same-server', 'size-ok', 'retry-1'].map((name) => [name, TEST_KEY]))

// Logins of a test that is not about them: every request is a viewer's. access.test.mjs has the real ones.
export const EVERYBODY_LOGGED_IN = { any: true, sessionOf: () => ({ login: 'ana', id: 'session-of-ana' }) }

// Starts the monitor HTTP server on an ephemeral loopback port; `rest` goes to createMonitorHttpServer as it is.
export async function startMonitorServer({ store = makeStubStore(), reportKeys = TEST_REPORT_KEYS, logins = EVERYBODY_LOGGED_IN, ...rest } = {}) {
  const server = createMonitorHttpServer({ store, reportKeys, logins, ...rest })
  await new Promise((resolvePromise, reject) => {
    server.once('error', reject)
    server.once('listening', resolvePromise)
    server.listen(0, '127.0.0.1')
  })
  const {port} = server.address()
  return {
    server,
    port,
    store,
    async close() {
      await new Promise((resolvePromise) => {
        server.close(() => resolvePromise())
        server.closeIdleConnections?.()
        server.closeAllConnections?.()
      })
    },
  }
}

// Sends a request using the raw target path, so traversal strings are not normalized by a client helper.
export function rawRequest({ port, method = 'GET', path = '/', headers = {}, body }) {
  return new Promise((resolvePromise, reject) => {
    const payload = body === undefined ? null : Buffer.isBuffer(body) ? body : Buffer.from(body)
    const requestHeaders = { ...headers }
    if (payload) {
      requestHeaders['Content-Length'] = payload.length
    }
    if (!Object.hasOwn(requestHeaders, 'Connection')) {
      requestHeaders.Connection = 'close'
    }
    const request = httpRequest({ host: '127.0.0.1', port, method, path, headers: requestHeaders }, (response) => {
      const chunks = []
      response.on('data', (chunk) => chunks.push(chunk))
      response.on('end', () => {
        resolvePromise({
          status: response.statusCode,
          headers: response.headers,
          body: Buffer.concat(chunks).toString('utf8'),
        })
      })
    })
    request.setTimeout(PATIENCE_MS, () => request.destroy(new Error(`request timed out: ${method} ${path}`)))
    request.on('error', reject)
    request.end(payload ?? undefined)
  })
}

// Runs a node script to completion without blocking this process's in-process monitor server, feeding it input on stdin.
export function runNodeScript(scriptPath, argumentsList, input = '') {
  return new Promise((resolvePromise, reject) => {
    const child = spawn(process.execPath, [scriptPath, ...argumentsList], { stdio: ['pipe', 'pipe', 'pipe'] })
    let stdout = ''
    let stderr = ''
    const timer = setTimeout(() => child.kill(), PATIENCE_MS)
    child.stdout.on('data', (chunk) => {
      stdout += chunk
    })
    child.stderr.on('data', (chunk) => {
      stderr += chunk
    })
    child.on('error', (error) => {
      clearTimeout(timer)
      reject(error)
    })
    child.on('close', (code) => {
      clearTimeout(timer)
      resolvePromise({ code, stdout, stderr })
    })
    child.stdin.end(input)
  })
}

// Sends a JSON report to /report.
export function postReport(port, report, key = TEST_KEY) {
  return rawRequest({
    port,
    method: 'POST',
    path: '/report',
    headers: { 'Content-Type': 'application/json', Authorization: `Bearer ${key}` },
    body: JSON.stringify(report),
  })
}

// Rejects a test when its promise does not settle within a generous deadline.
export function withDeadline(promise, milliseconds, message) {
  return new Promise((resolvePromise, reject) => {
    const timer = setTimeout(() => reject(new Error(message)), milliseconds)
    promise.then(
      (value) => {
        clearTimeout(timer)
        resolvePromise(value)
      },
      (error) => {
        clearTimeout(timer)
        reject(error)
      },
    )
  })
}
