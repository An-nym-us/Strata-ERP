// Report keys, page logins and encryption: the wrong key, another server's key, too many tries, a session that ends,
// a page of another site, and a hub that answers over TLS only.
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { request as httpsRequest } from 'node:https'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'

import { bearerKeyOf, hashPassword, isPasswordHash, keysMatch, MOST_KEY_LENGTH, MOST_PASSWORD_LENGTH, passwordMatches } from '../src/keys.mjs'
import { createLogins, TRIES_BEFORE_WAITING } from '../src/logins.mjs'
import { reportKeyOf } from '../src/http-server.mjs'
import { makeStubStore, postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'

const KEY = 'erp-1-key-0123456789-abcdefghijklmnopqrstuv'
const OTHER = 'erp-2-key-0123456789-abcdefghijklmnopqrstuv'
const PASSWORD = 'a long password for ana'
const viewers = new Map([['ana', hashPassword(PASSWORD)]])

test('a key matches only itself, and a short or missing one never', () => {
  assert.equal(keysMatch(KEY, KEY), true)
  assert.equal(keysMatch(KEY, OTHER), false)
  assert.equal(keysMatch(KEY, `${KEY}x`), false)
  assert.equal(keysMatch(KEY, KEY.slice(0, -1)), false)
  assert.equal(keysMatch(KEY, null), false)
  assert.equal(keysMatch(undefined, KEY), false) // a server nobody gave a key
  assert.equal(keysMatch('short-key', 'short-key'), false)
})

test('a password is kept as a hash that only it matches', () => {
  const stored = viewers.get('ana')
  assert.equal(isPasswordHash(stored), true)
  assert.equal(stored.includes(PASSWORD), false)
  assert.equal(passwordMatches(PASSWORD, stored), true)
  assert.equal(passwordMatches(`${PASSWORD} `, stored), false)
  assert.equal(passwordMatches(PASSWORD, stored.replace('scrypt$32768', 'scrypt$1048576')), false) // no file asks for more work
  assert.notEqual(hashPassword(PASSWORD), stored) // a salt of its own each time
  assert.throws(() => hashPassword('eleven char'), /12 characters/)
})

test('report keys and page passwords use the same bounds when they are made and when they are checked', () => {
  const longestKey = 'k'.repeat(MOST_KEY_LENGTH)
  const tooLongKey = 'k'.repeat(MOST_KEY_LENGTH + 1)
  assert.equal(keysMatch(longestKey, longestKey), true)
  assert.equal(keysMatch(tooLongKey, tooLongKey), false)
  assert.equal(keysMatch(longestKey, tooLongKey), false)
  assert.equal(keysMatch(tooLongKey, longestKey), false)
  const bearer = (value) => bearerKeyOf({ headers: { authorization: `Bearer ${value}` } })
  assert.equal(bearer(longestKey), longestKey)
  assert.equal(bearer(tooLongKey), null)
  assert.equal(bearer('short'), null)

  const longestPassword = 'p'.repeat(MOST_PASSWORD_LENGTH)
  const stored = hashPassword(longestPassword)
  assert.equal(passwordMatches(longestPassword, stored), true)
  assert.equal(passwordMatches(`${longestPassword}p`, stored), false)
  assert.throws(() => hashPassword(`${longestPassword}p`), new RegExp(`at most ${MOST_PASSWORD_LENGTH} characters`))
  assert.equal(passwordMatches('a'.repeat(12), hashPassword('a'.repeat(12))), true)
})

test('logins: a session for the right password, a wait after too many wrong ones, and none once it is over', () => {
  let now = 0
  const logins = createLogins({ viewers, clock: () => now })
  const cookie = (token) => ({ headers: { cookie: `other=1; monitor_session=${token}` } })
  assert.equal(logins.logIn('ana', 'wrong', '10.0.0.1'), null)
  assert.equal(logins.logIn('nobody', PASSWORD, '10.0.0.2'), null)
  const { token } = logins.logIn('ana', PASSWORD, '10.0.0.1')
  assert.equal(logins.viewerOf(cookie(token)), 'ana')
  assert.equal(logins.viewerOf(cookie(`${token}x`)), null)
  for (let tries = 0; tries < TRIES_BEFORE_WAITING; tries += 1) {
    assert.equal(logins.logIn('ana', 'wrong', `10.0.1.${tries}`), null) // from many addresses: the login waits
  }
  assert.deepEqual(logins.logIn('ana', PASSWORD, '10.0.0.9'), { wait: true })
  now += 61 * 1000
  assert.ok(logins.logIn('ana', PASSWORD, '10.0.0.9').token)
  for (let tries = 0; tries < TRIES_BEFORE_WAITING; tries += 1) {
    logins.logIn(`guess${tries}`, 'wrong', '10.0.0.3') // from one address: the address waits
  }
  assert.deepEqual(logins.logIn('ana', PASSWORD, '10.0.0.3'), { wait: true })
  for (let tries = 0; tries < TRIES_BEFORE_WAITING; tries += 1) {
    logins.logIn(`proxied${tries}`, 'wrong', null) // behind a proxy the address is not known (S34)
  }
  assert.ok(logins.logIn('ana', PASSWORD, null).token) // and one guesser locks nobody else out
  now += 12 * 3600 * 1000
  assert.equal(logins.viewerOf(cookie(token)), null)
  const later = logins.logIn('ana', PASSWORD, '10.0.0.1').token
  logins.logOut(cookie(later))
  assert.equal(logins.viewerOf(cookie(later)), null)
  const removed = createLogins({ viewers: new Map(viewers), clock: () => now })
  const kept = removed.logIn('ana', PASSWORD, '10.0.0.1').token
  assert.equal(createLogins({ viewers: new Map(), clock: () => now }).viewerOf(cookie(kept)), null)
})

test('a report counts only with the key of the server it names', async () => {
  const keys = new Map([['erp-1', KEY], ['erp-2', OTHER]])
  const running = await startMonitorServer({ store: makeStubStore(), reportKeys: keys })
  try {
    const report = { ...sampleStrataReport(), server: 'erp-1' }
    assert.equal((await postReport(running.port, report, OTHER)).status, 403) // another server's key
    assert.equal((await postReport(running.port, { ...report, server: 'erp-3' }, KEY)).status, 403) // a server without one
    assert.equal((await postReport(running.port, report, 'x'.repeat(40))).status, 403)
    const none = await rawRequest({ port: running.port, method: 'POST', path: '/report', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(report) })
    assert.equal(none.status, 403)
    assert.equal(running.store.reports.length, 0)
    assert.equal((await postReport(running.port, report, KEY)).status, 204)
    assert.equal(running.store.reports.length, 1)
  } finally {
    await running.close()
  }
})

test("a database's server behind the front door reports as <server>.<database>, with its server's key only", async () => {
  const keys = new Map([['erp', KEY], ['erp.eu', OTHER]])
  assert.equal(reportKeyOf(keys, 'erp.acme'), KEY)
  assert.equal(reportKeyOf(keys, 'erp.eu.acme'), OTHER) // the longest server name before a dot
  assert.equal(reportKeyOf(keys, 'erp.eu'), OTHER)
  assert.equal(reportKeyOf(keys, 'erp.'), undefined) // a database has a name
  assert.equal(reportKeyOf(keys, 'erpx.acme'), undefined)
  assert.equal(reportKeyOf(keys, 'acme.erp'), undefined)
  const running = await startMonitorServer({ store: makeStubStore(), reportKeys: keys })
  try {
    const report = { ...sampleStrataReport(), server: 'erp.acme' }
    assert.equal((await postReport(running.port, report, OTHER)).status, 403) // erp.eu's key is not erp's
    assert.equal((await postReport(running.port, report, KEY)).status, 204)
    assert.equal(running.store.reports.length, 1)
  } finally {
    await running.close()
  }
})

test('with viewers the page asks for a login, and a session opens it', async () => {
  const logins = createLogins({ viewers })
  const running = await startMonitorServer({ logins })
  const json = { 'Content-Type': 'application/json' }
  const logIn = (body, headers = {}) => rawRequest({ port: running.port, method: 'POST', path: '/login', headers: { ...json, ...headers }, body: JSON.stringify(body) })
  try {
    const first = await rawRequest({ port: running.port, path: '/' })
    assert.equal(first.status, 303)
    assert.equal(first.headers.location, '/login')
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview' })).status, 401)
    assert.equal((await rawRequest({ port: running.port, path: '/login' })).status, 200)
    assert.equal((await rawRequest({ port: running.port, path: '/login.js' })).status, 200)
    assert.equal((await logIn({ login: 'ana', password: 'wrong' })).status, 401)
    assert.equal((await logIn({ login: 'ana', password: PASSWORD }, { Origin: 'https://evil.example' })).status, 403)
    const plain = await rawRequest({ port: running.port, method: 'POST', path: '/login', headers: { 'Content-Type': 'text/plain' }, body: JSON.stringify({ login: 'ana', password: PASSWORD }) })
    assert.equal(plain.status, 403)
    const right = await logIn({ login: 'ana', password: PASSWORD })
    assert.equal(right.status, 204)
    const cookie = right.headers['set-cookie'][0]
    assert.match(cookie, /^monitor_session=[A-Za-z0-9_-]{43}; HttpOnly; SameSite=Strict; Path=\/; Max-Age=43200$/) // no Secure without TLS
    const session = { Cookie: cookie.split(';')[0] }
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview', headers: session })).status, 200)
    assert.equal((await rawRequest({ port: running.port, path: '/', headers: session })).status, 200)
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview', headers: { ...session, 'Sec-Fetch-Site': 'cross-site' } })).status, 401)
    assert.equal((await rawRequest({ port: running.port, method: 'POST', path: '/logout', headers: session })).status, 204)
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview', headers: session })).status, 401)
  } finally {
    await running.close()
  }
})

test('without viewers there is no login page and no login', async () => {
  const running = await startMonitorServer({ logins: createLogins({ viewers: new Map() }) })
  try {
    assert.equal((await rawRequest({ port: running.port, path: '/login', headers: { Host: 'localhost' } })).status, 404)
    const tried = await rawRequest({ port: running.port, method: 'POST', path: '/login', headers: { Host: 'localhost', 'Content-Type': 'application/json' }, body: '{}' })
    assert.equal(tried.status, 404)
  } finally {
    await running.close()
  }
})

test('with a certificate the hub answers over TLS, and its session cookie is for TLS only', async (context) => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-tls-'))
  try {
    try {
      const subject = ['-subj', '/CN=localhost', '-addext', 'subjectAltName=DNS:localhost']
      execFileSync('openssl', ['req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256', '-nodes', '-days', '1', '-keyout', join(folder, 'key.pem'), '-out', join(folder, 'cert.pem'), ...subject], { stdio: 'ignore' })
    } catch {
      context.skip('openssl is not on the PATH to make a certificate')
      return
    }
    const tls = { cert: readFileSync(join(folder, 'cert.pem')), key: readFileSync(join(folder, 'key.pem')) }
    const running = await startMonitorServer({ logins: createLogins({ viewers }), tls })
    try {
      const answer = await new Promise((done, failed) => {
        const body = JSON.stringify({ login: 'ana', password: PASSWORD })
        const asked = httpsRequest({ host: '127.0.0.1', servername: 'localhost', port: running.port, method: 'POST', path: '/login', ca: tls.cert, headers: { Host: 'localhost', 'Content-Type': 'application/json', 'Content-Length': Buffer.byteLength(body) } }, (response) => {
          response.resume()
          response.on('end', () => done(response))
        })
        asked.on('error', failed)
        asked.end(body)
      })
      assert.equal(answer.statusCode, 204)
      assert.match(answer.headers['set-cookie'][0], /; Secure$/)
      await assert.rejects(rawRequest({ port: running.port, path: '/login' })) // plain HTTP is not answered
    } finally {
      await running.close()
    }
  } finally {
    rmSync(folder, { recursive: true, force: true })
  }
})
