// Who may see the page, log in and report, which cookies are for HTTPS only, and where the hub refuses to listen.
import assert from 'node:assert/strict'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'
import { spawnSync } from 'node:child_process'
import { fileURLToPath } from 'node:url'

import { createProxyList } from '../src/addresses.mjs'
import { allowLogin, allowReport, assertSafeInterface, isLoopbackAddress, listeningLine, needsSecureCookie, pageSessionOf } from '../src/guard.mjs'

const hubPath = fileURLToPath(new URL('../hub.mjs', import.meta.url))

const json = { host: '127.0.0.1:8790', 'content-type': 'application/json', authorization: 'Bearer some-key' }

const logins = { any: true, sessionOf: (request, secure) => (secure && request.headers.cookie === 'monitor_session=right' ? { login: 'ana', id: 'one' } : null) }
const from = (address, headers) => ({ socket: { remoteAddress: address }, headers })

test('the page is for whoever logged in, from anywhere, and never for a page of another site', () => {
  const cookie = 'monitor_session=right'
  assert.deepEqual(pageSessionOf(from('10.0.0.5', { host: 'monitor.example', cookie }), logins, true), { login: 'ana', id: 'one' })
  for (const address of ['127.0.0.1', '::1', '::ffff:127.0.0.1']) {
    assert.equal(isLoopbackAddress(address), true)
    for (const host of ['localhost', '127.0.0.1:8790', '[::1]:8790']) {
      assert.equal(pageSessionOf(from(address, { host }), logins, true), null) // a forwarder on this computer looks just so
    }
  }
  assert.equal(isLoopbackAddress('10.0.0.5'), false)
  for (const [extra, allowed] of [
    [{ 'sec-fetch-site': 'same-origin', origin: 'http://monitor.example' }, true],
    [{ 'sec-fetch-site': 'none' }, true],
    [{ 'sec-fetch-site': 'cross-site' }, false],
    [{ 'sec-fetch-site': 'same-site' }, false],
    [{ origin: 'http://evil.example' }, false],
    [{ origin: 'http://monitor.example:8791' }, false],
    [{ origin: 'null' }, false],
  ]) {
    assert.equal(pageSessionOf(from('10.0.0.5', { host: 'monitor.example', cookie, ...extra }), logins, true) !== null, allowed, JSON.stringify(extra))
  }
})

test('a login is tried from the hub\'s own page only, and only when there are viewers', () => {
  const headers = { host: 'monitor.example', 'content-type': 'application/json' }
  assert.equal(allowLogin(from('10.0.0.5', headers), logins), true)
  assert.equal(allowLogin(from('10.0.0.5', { ...headers, 'content-type': 'text/plain' }), logins), false)
  assert.equal(allowLogin(from('10.0.0.5', { ...headers, origin: 'https://evil.example' }), logins), false)
  assert.equal(allowLogin(from('127.0.0.1', headers), { any: false }), false)
})

test('a report is JSON said to be so with a key, which no page of another site can send', () => {
  assert.equal(allowReport(from('10.0.0.5', json)), true) // from anywhere: its key decides
  assert.equal(allowReport(undefined), false)
  assert.equal(allowReport(from('127.0.0.1', { ...json, 'content-type': 'Application/JSON; charset=utf-8' })), true)
  for (const type of ['text/plain', 'application/x-www-form-urlencoded', 'multipart/form-data', '', undefined]) {
    assert.equal(allowReport(from('127.0.0.1', { ...json, 'content-type': type })), false, String(type))
  }
  assert.equal(allowReport(from('127.0.0.1', { ...json, origin: 'http://127.0.0.1:8790' })), false)
  assert.equal(allowReport(from('127.0.0.1', { ...json, authorization: undefined })), false)
})

test('a session cookie is for HTTPS only, but for a browser that asks the hub itself under a name of this computer', () => {
  const plain = { encrypted: false, viaProxy: false }
  for (const host of ['localhost', 'LOCALHOST:8790', '127.0.0.1', '[::1]:8790']) {
    assert.equal(needsSecureCookie(from('127.0.0.1', { host }), plain), false, host)
    assert.equal(needsSecureCookie(from('127.0.0.1', { host }), { ...plain, encrypted: true }), true)
    assert.equal(needsSecureCookie(from('127.0.0.1', { host }), { ...plain, viaProxy: true }), true)
  }
  for (const host of ['monitor.example', '127.0.0.1.evil.example', 'localhost.evil.example', '127.0.0.2:8790', 'localho\u017ft', '', undefined]) {
    assert.equal(needsSecureCookie(from('127.0.0.1', { host }), plain), true, String(host))
  }
})

test('beyond this computer the hub needs encryption, its own or a named proxy\'s, and a viewer', () => {
  const nobody = createProxyList()
  const viewers = new Map([['ana', 'hash']])
  for (const httpInterface of ['127.0.0.1', '::1']) {
    assert.doesNotThrow(() => assertSafeInterface({ httpInterface, viewers: new Map(), proxies: nobody }))
  }
  assert.throws(() => assertSafeInterface({ httpInterface: '0.0.0.0', viewers }), /tls_certificate and tls_key/u)
  assert.throws(() => assertSafeInterface({ httpInterface: '0.0.0.0', viewers, tlsCertificate: 'c' }), /tls_certificate and tls_key/u)
  assert.throws(() => assertSafeInterface({ httpInterface: '0.0.0.0', viewers: new Map(), tlsCertificate: 'c', tlsKey: 'k' }), /viewer/u)
  assert.doesNotThrow(() => assertSafeInterface({ httpInterface: '0.0.0.0', viewers, tlsCertificate: 'c', tlsKey: 'k' }))
  assert.throws(() => assertSafeInterface({ httpInterface: '0.0.0.0', viewers, proxies: nobody }), /or proxy_from/u)
  assert.doesNotThrow(() => assertSafeInterface({ httpInterface: '0.0.0.0', viewers, proxies: createProxyList(['10.0.0.5']) }))
  assert.throws(() => assertSafeInterface({ httpInterface: '0.0.0.0', viewers: new Map(), proxies: createProxyList(['10.0.0.5']) }), /viewer/u)
})

test('at start one line says where the hub listens and whom it believes', () => {
  assert.equal(
    listeningLine({ host: '127.0.0.1', port: 8790, encrypted: false, proxies: createProxyList() }),
    'Strata monitor listening on http://127.0.0.1:8790/, believing X-Forwarded-For from nobody',
  )
  assert.equal(
    listeningLine({ host: '::', port: 8791, encrypted: true, proxies: createProxyList(['10.0.0.5', '172.18.0.0/28']) }),
    'Strata monitor listening on https://[::]:8791/, believing X-Forwarded-For from the proxies 10.0.0.5, 172.18.0.0/28',
  )
})

test('hub refuses a non-loopback http_interface and names the missing security pieces', () => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-guard-'))
  const configPath = join(folder, 'monitor.conf')
  writeFileSync(configPath, '[options]\nhttp_interface = 0.0.0.0\nhttp_port = 8790\n', 'utf8')
  try {
    const run = spawnSync(process.execPath, [hubPath, '-c', configPath], { encoding: 'utf8' })
    assert.equal(run.status, 1)
    assert.match(run.stderr, /tls_certificate and tls_key .*proxy_from.* and a \[viewer:<login>\] section/u)
    assert.equal(run.stdout.includes('listening'), false)
  } finally {
    rmSync(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
  }
})
