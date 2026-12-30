// Report keys, page logins and encryption: the wrong key, another server's key, too many tries, a session that ends,
// a page of another site, and a hub that answers over TLS only.
import assert from 'node:assert/strict'
import { request as httpsRequest } from 'node:https'
import test from 'node:test'

import { MOST_KEY_LENGTH, MOST_PASSWORD_LENGTH, bearerKeyOf, hashPassword, isPasswordHash, keysMatch, passwordMatches } from '../src/keys.mjs'
import { createProxyList } from '../src/addresses.mjs'
import { MOST_SESSIONS, createLogins } from '../src/logins.mjs'
import { NO_OPENSSL, makeCertificate } from './support/certificate.mjs'
import { makeStubStore, postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { doTimes } from '../../client/tests/waiting.js'

const KEY = 'erp-1-key-0123456789-abcdefghijklmnopqrstuv'
const OTHER = 'erp-2-key-0123456789-abcdefghijklmnopqrstuv'
const PASSWORD = 'a long password for ana'
const WRONG = 'a wrong password'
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

test('a password is kept as a hash that only it matches', async () => {
  const stored = viewers.get('ana')
  assert.equal(isPasswordHash(stored), true)
  assert.equal(stored.includes(PASSWORD), false)
  assert.equal(await passwordMatches(PASSWORD, stored), true)
  assert.equal(await passwordMatches(`${PASSWORD} `, stored), false)
  assert.equal(await passwordMatches(PASSWORD, stored.replace('scrypt$32768', 'scrypt$1048576')), false) // no file asks for more work
  assert.notEqual(hashPassword(PASSWORD), stored) // a salt of its own each time
  assert.throws(() => hashPassword('eleven char'), /12 characters/u)
})

test('report keys and page passwords use the same bounds when they are made and when they are checked', async () => {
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
  assert.equal(await passwordMatches(longestPassword, stored), true)
  assert.equal(await passwordMatches(`${longestPassword}p`, stored), false)
  assert.throws(() => hashPassword(`${longestPassword}p`), new RegExp(`at most ${MOST_PASSWORD_LENGTH} characters`, 'u'))
  assert.equal(await passwordMatches('a'.repeat(12), hashPassword('a'.repeat(12))), true)
})

// A request that carries these cookies.
const viewerOf = (logins, request, secure = false) => logins.sessionOf(request, secure)?.login ?? null
const withCookie = (cookie) => ({ headers: { cookie } })
const session = (token) => withCookie(`other=1; monitor_session=${token}`)

test('logins: a session for the right password, and none once it is over', async () => {
  let now = 0
  const logins = createLogins({ viewers, clock: () => now })
  assert.equal(await logins.logIn('ana', WRONG, { address: '10.0.0.1' }), null)
  assert.equal(await logins.logIn('nobody', PASSWORD, { address: '10.0.0.2' }), null)
  await Promise.all([undefined, null, 7, {}, { toString: 1, valueOf: 1 }, ['ana']].entries().map(async ([index, odd]) => {
    assert.equal(await logins.logIn(odd, PASSWORD, { address: `10.0.4.${index}` }), null) // no name, and no error either
  }))
  const { token } = await logins.logIn('ana', PASSWORD, { address: '10.0.0.1' })
  assert.match(token, /^[A-Za-z0-9_-]{43}$/u)
  assert.equal(viewerOf(logins, session(token)), 'ana')
  assert.equal(viewerOf(logins, session(`${token}x`)), null)
  assert.equal(viewerOf(logins, { headers: {} }), null)
  now += (12 * 3600 * 1000) - 1
  assert.equal(viewerOf(logins, session(token)), 'ana')
  now += 1
  assert.equal(viewerOf(logins, session(token)), null)
  const later = (await logins.logIn('ana', PASSWORD, { address: '10.0.0.1' })).token
  logins.logOut(session(later))
  assert.equal(viewerOf(logins, session(later)), null)
  const left = new Map(viewers)
  const changed = createLogins({ viewers: left, clock: () => now })
  const kept = (await changed.logIn('ana', PASSWORD, { address: '10.0.0.1' })).token
  left.delete('ana')
  assert.equal(viewerOf(changed, session(kept)), null) // whoever is no viewer any more has no session
})

test('a viewer has only so many sessions: one more ends the oldest, and nobody else\'s', async () => {
  const both = new Map([...viewers, ['ben', viewers.get('ana')]])
  const logins = createLogins({ viewers: both, clock: () => 0, checkPassword: async () => true })
  const bens = (await logins.logIn('ben', PASSWORD, { address: '10.0.0.2' })).token
  const tokens = await doTimes(MOST_SESSIONS + 1, async () => (await logins.logIn('ana', PASSWORD, { address: '10.0.0.1' })).token)
  assert.deepEqual(tokens.map((token) => viewerOf(logins, session(token))), [null, ...Array(MOST_SESSIONS).fill('ana')])
  assert.equal(viewerOf(logins, session(bens)), 'ben')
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
    assert.equal((await logIn({ login: 'ana', password: WRONG })).status, 401)
    assert.equal((await logIn({ login: 'ana', password: PASSWORD }, { Origin: 'https://evil.example' })).status, 403)
    const plain = await rawRequest({ port: running.port, method: 'POST', path: '/login', headers: { 'Content-Type': 'text/plain' }, body: JSON.stringify({ login: 'ana', password: PASSWORD }) })
    assert.equal(plain.status, 403)
    const right = await logIn({ login: 'ana', password: PASSWORD })
    assert.equal(right.status, 204)
    const [cookie, browser] = right.headers['set-cookie']
    assert.match(browser, /^monitor_browser=[^;]+; HttpOnly; SameSite=Strict; Path=\/login; Max-Age=7776000$/u)
    assert.match(cookie, /^monitor_session=[A-Za-z0-9_-]{43}; HttpOnly; SameSite=Strict; Path=\/; Max-Age=43200$/u) // no Secure without TLS
    const loggedIn = { Cookie: cookie.split(';')[0] }
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview', headers: { Cookie: browser.split(';')[0] } })).status, 401) // no session
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview', headers: loggedIn })).status, 200)
    assert.equal((await rawRequest({ port: running.port, path: '/', headers: loggedIn })).status, 200)
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview', headers: { ...loggedIn, 'Sec-Fetch-Site': 'cross-site' } })).status, 401)
    assert.equal((await rawRequest({ port: running.port, path: '/logout', headers: loggedIn })).status, 405) // a link logs nobody out
    assert.equal((await rawRequest({ port: running.port, method: 'POST', path: '/logout', headers: { ...loggedIn, Origin: 'https://evil.example' } })).status, 401)
    const out = await rawRequest({ port: running.port, method: 'POST', path: '/logout', headers: loggedIn })
    assert.equal(out.status, 204)
    assert.match(out.headers['set-cookie'][0], /^monitor_session=; HttpOnly; SameSite=Strict; Path=\/; Max-Age=0$/u)
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview', headers: loggedIn })).status, 401)
  } finally {
    await running.close()
  }
})

test('every page and data route asks for a login, whatever a request says of where it comes from', async () => {
  const store = makeStubStore()
  const proxies = createProxyList(['127.0.0.1'])
  await inTurn([{ logins: createLogins({ viewers }) }, { logins: createLogins({ viewers }), proxies }, { logins: createLogins({ viewers: new Map() }) }], async (settings) => {
    const running = await startMonitorServer({ store, ...settings })
    try {
      await inTurn([['GET', '/'], ['GET', '/page.js'], ['GET', '/api/overview'], ['GET', '/api/series?source=erp-1&kind=strata&minutes=15'], ['DELETE', '/api/source/erp-1'], ['POST', '/logout'], ['GET', '/missing']], async ([method, path]) => {
        await inTurn([{ Host: 'localhost' }, { Host: '127.0.0.1:8790' }, { Host: 'localhost', 'X-Forwarded-For': '127.0.0.1' }, { Cookie: 'monitor_session=' }], async (headers) => {
          const answer = await rawRequest({ port: running.port, method, path, headers })
          assert.ok([303, 401, 403].includes(answer.status), `${method} ${path} ${JSON.stringify(headers)}: ${answer.status}`)
          assert.ok(answer.body.length < 100, path)
        })
      })
    } finally {
      await running.close()
    }
  })
  assert.deepEqual(store.deleted, [])
})

test('without viewers nobody can log in either', async () => {
  const running = await startMonitorServer({ logins: createLogins({ viewers: new Map() }) })
  try {
    await Promise.all(['/login', '/login.js', '/page.css'].map(async (path) => {
      assert.equal((await rawRequest({ port: running.port, path, headers: { Host: 'localhost' } })).status, 403, path)
    }))
    const tried = await rawRequest({ port: running.port, method: 'POST', path: '/login', headers: { Host: 'localhost', 'Content-Type': 'application/json' }, body: '{}' })
    assert.equal(tried.status, 403)
  } finally {
    await running.close()
  }
})

test('with a certificate the hub answers over TLS, and its session cookie is for TLS only', async (context) => {
  const tls = makeCertificate()
  if (!tls) {
    context.skip(NO_OPENSSL)
    return
  }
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
    assert.equal(answer.headers['set-cookie'].length, 2)
    for (const cookie of answer.headers['set-cookie']) {
      assert.match(cookie, /; Secure$/u)
    }
    await assert.rejects(rawRequest({ port: running.port, path: '/login' })) // plain HTTP is not answered
  } finally {
    await running.close()
  }
})
