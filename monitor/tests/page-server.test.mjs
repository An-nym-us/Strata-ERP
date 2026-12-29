// Fixed page-file serving, traversal refusal, security headers, APIs and the no-markup-parsing page rule.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import test from 'node:test'

import { makeStubStore, missingSecurityHeaders, rawRequest, startMonitorServer } from './support/helpers.mjs'
import { inTurn } from '../../client/src/shared/in-turn.js'

test('only the three fixed page files are served and every answer carries security headers', async () => {
  const running = await startMonitorServer({ store: makeStubStore() })
  try {
    const allowed = [
      ['/', 'text/html'],
      ['/page.js', 'text/javascript'],
      ['/page.css', 'text/css'],
    ]
    await Promise.all(allowed.map(async ([path, contentType]) => {
      const answer = await rawRequest({ port: running.port, path })
      assert.equal(answer.status, 200, path)
      assert.ok(answer.headers['content-type'].startsWith(contentType), path)
      assert.deepEqual(missingSecurityHeaders(answer.headers), [], path)
      assert.ok(answer.body.length > 100, path)
    }))
    const refused = [
      '/package.json',
      '/hub.mjs',
      '/index.html',
      '/page/index.html',
      '/../package.json',
      '/page/../hub.mjs',
      '/%2e%2e/package.json',
      '/page/%2e%2e/hub.mjs',
      '/missing',
    ]
    await inTurn(refused, async (path) => {
      const answer = await rawRequest({ port: running.port, path })
      assert.equal(answer.status, 404, path)
      assert.deepEqual(missingSecurityHeaders(answer.headers), [], path)
      assert.equal(answer.body.includes('monitor_sample'), false, path)
    })
  } finally {
    await running.close()
  }
})

test('overview passes through states and series validates minutes and thins to 2,000 points', async () => {
  const now = new Date('2026-01-02T03:04:05.000Z')
  const store = makeStubStore({
    listOverview: async () => [
      { name: 'erp-1', kind: 'strata', state: 'live', first_seen: now.toISOString(), last_seen: now.toISOString(), last_heard_seconds: 0, latest: { host: { cpu_percent: 1 } }, latest_at: now.toISOString() },
    ],
    listSeries: async ({ source, kind, minutes, now: requestNow }) => {
      assert.equal(source, 'erp-1')
      assert.equal(kind, 'strata')
      assert.equal(minutes, 15)
      return Array.from({ length: 2500 }, (_, index) => ({
        taken_at: new Date(requestNow.getTime() - 2500000 + (index * 1000)).toISOString(),
        data: { index },
      }))
    },
  })
  const running = await startMonitorServer({ store, clock: () => now })
  try {
    const overview = await rawRequest({ port: running.port, path: '/api/overview' })
    assert.equal(overview.status, 200)
    assert.deepEqual(missingSecurityHeaders(overview.headers), [])
    const overviewBody = JSON.parse(overview.body)
    assert.equal(overviewBody.generated_at, now.toISOString())
    assert.equal(overviewBody.sources[0].state, 'live')

    const series = await rawRequest({ port: running.port, path: '/api/series?source=erp-1&kind=strata&minutes=15' })
    assert.equal(series.status, 200)
    const seriesBody = JSON.parse(series.body)
    assert.equal(seriesBody.resolution_seconds, 1)
    assert.equal(seriesBody.points.length, 2000)
    assert.equal(seriesBody.points[0].data.index, 0)
    assert.equal(seriesBody.points[1999].data.index, 2499)
    await Promise.all(['0', '129601', 'abc', '1.5', ''].map(async (minutes) => {
      const invalid = await rawRequest({ port: running.port, path: `/api/series?source=erp-1&kind=strata&minutes=${minutes}` })
      assert.equal(invalid.status, 400, minutes)
      assert.deepEqual(missingSecurityHeaders(invalid.headers), [])
    }))
    const wrongKind = await rawRequest({ port: running.port, path: '/api/series?source=erp-1&kind=other&minutes=15' })
    assert.equal(wrongKind.status, 400)
  } finally {
    await running.close()
  }
})

test('DELETE removes a source by name and rejects wrong methods or names', async () => {
  const store = makeStubStore()
  store.deleteSource = async (name) => {
    store.deleted.push(name)
    return name === 'erp-1'
  }
  const running = await startMonitorServer({ store })
  try {
    const removed = await rawRequest({ port: running.port, method: 'DELETE', path: '/api/source/erp-1' })
    assert.equal(removed.status, 204)
    assert.deepEqual(missingSecurityHeaders(removed.headers), [])
    assert.deepEqual(store.deleted, ['erp-1'])
    await Promise.all(['/api/source/.', '/api/source/..', '/api/source/%2e', '/api/source/%2e%2e'].map(async (dotPath) => {
      const dotName = await rawRequest({ port: running.port, method: 'DELETE', path: dotPath })
      assert.equal(dotName.status, 400, dotPath)
      assert.deepEqual(missingSecurityHeaders(dotName.headers), [], dotPath)
    }))
    assert.deepEqual(store.deleted, ['erp-1'])
    const missing = await rawRequest({ port: running.port, method: 'DELETE', path: '/api/source/other' })
    assert.equal(missing.status, 404)
    assert.deepEqual(missingSecurityHeaders(missing.headers), [])
    const badName = await rawRequest({ port: running.port, method: 'DELETE', path: '/api/source/bad%2Fname' })
    assert.equal(badName.status, 400)
    const wrongMethod = await rawRequest({ port: running.port, method: 'GET', path: '/api/source/erp-1' })
    assert.equal(wrongMethod.status, 405)
    assert.equal(wrongMethod.headers.allow, 'DELETE')
  } finally {
    await running.close()
  }
})

test('page code never uses markup parsing sinks and includes SVG charts, legends, tooltips and 1 s refresh', () => {
  const script = readFileSync(new URL('../page/page.js', import.meta.url), 'utf8')
  const style = readFileSync(new URL('../page/page.css', import.meta.url), 'utf8')
  const markup = readFileSync(new URL('../page/index.html', import.meta.url), 'utf8')
  assert.doesNotMatch(script, /\b(innerHTML|outerHTML|insertAdjacentHTML|document\.write)\b/u)
  assert.match(script, /createElementNS\(/u)
  assert.match(script, /textContent/u)
  assert.match(script, /REFRESH_INTERVAL_MS = 1000/u)
  assert.match(script, /setInterval\(\(\) => void refreshAll\(\), REFRESH_INTERVAL_MS\)/u)
  assert.match(script, /chart-legend/u)
  assert.match(script, /chart-tooltip/u)
  assert.match(style, /\.chart-line\s*\{[^}]*stroke-width:\s*2px/su)
  assert.match(style, /\.chart-grid\s*\{[^}]*stroke:/su)
  assert.match(markup, /<script type="module" src="\/page\.js"><\/script>/u)
  assert.doesNotMatch(markup, /\sstyle=/iu)
  assert.match(markup, /data-minutes="10080"/u)
  assert.match(markup, /data-minutes="43200"/u)
  assert.match(markup, /data-minutes="129600"/u)
  assert.match(markup, /refreshes every second/u)
})
