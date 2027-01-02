// What a stranger who reaches the hub's port cannot do: hide their address, lock a viewer out, keep the hub busy with
// passwords, or hold it with slow bodies and many connections. Time is always the test's own.
import assert from 'node:assert/strict'
import { EventEmitter } from 'node:events'
import { connect } from 'node:net'
import test from 'node:test'

import { countedAddress, createProxyList, networksOf, plainAddress, senderOf } from '../src/addresses.mjs'
import { BODY_TIME_MS } from '../src/connections.mjs'
import { READ_ON, readRequestBody } from '../src/http-body.mjs'
import { MOST_PASSWORD_LENGTH, hashPassword, isPasswordHash } from '../src/keys.mjs'
import { BROWSER_DAYS, MOST_LOGIN_LENGTH, TRIES_BEFORE_WAITING, TRIES_OF_ADDRESS, TRIES_OF_NETWORK, createLogins } from '../src/logins.mjs'
import { TEST_KEY, makeStubStore, postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'
import { doTimes, waitUntil } from '../../client/tests/waiting.js'
import { inTurn } from '../../client/src/shared/in-turn.js'

const PASSWORD = 'a long password for ana'
const WRONG = 'a wrong password'
const viewers = new Map([['ana', hashPassword(PASSWORD)]])
const LOCAL_PROXY = createProxyList(['127.0.0.1'])

// A password check that costs nothing and says yes to ana's password alone; `asked` counts what it was asked.
function quickCheck(asked = []) {
  return async (password, stored, { known, group }) => {
    asked.push({ stored, known, group })
    return password === PASSWORD && stored === viewers.get('ana')
  }
}

// Logs in over HTTP; `via` is what X-Forwarded-For says, `cookie` what the browser sends along.
function logIn(port, login, password, { via, cookie } = {}) {
  const headers = { 'Content-Type': 'application/json', ...(via && { 'X-Forwarded-For': via }), ...(cookie && { Cookie: cookie }) }
  return rawRequest({ port, method: 'POST', path: '/login', headers, body: JSON.stringify({ login, password }) })
}

test('a proxy is an address or a network that is not the whole internet', () => {
  const proxies = createProxyList(['10.0.0.5', '172.18.0.16/28', 'fd00:1::/124', '::1'])
  for (const address of ['10.0.0.5', '172.18.0.31', 'fd00:1::f', '::1']) {
    assert.equal(proxies.has(address), true, address)
  }
  for (const address of ['10.0.0.6', '172.18.0.32', 'fd00:1::10', '::2', '', 'x', null]) {
    assert.equal(proxies.has(address), false, String(address))
  }
  assert.doesNotThrow(() => createProxyList(['10.0.0.0/28', 'fd00::/124'])) // sixteen addresses, no more
  for (const wrong of ['', 'proxy.example', '10.0.0.0/27', '10.0.0.0/8', '0.0.0.0/0', '10.0.0.5/33', '10.0.0.5/', '10.0.0.5/8/8', '10.0.0.5/x', '::/0', 'fd00::/123', 'fd00::1/129', 'fe80::1%eth0']) {
    assert.throws(() => createProxyList([wrong]), /is not a proxy's address/u, wrong)
  }
})

test('a forwarding header is believed from a named proxy alone, and there only its last word', () => {
  const proxies = createProxyList(['10.0.0.5', '10.0.0.6'])
  const from = (remoteAddress, said) => senderOf({ socket: { remoteAddress }, headers: said === undefined ? {} : { 'x-forwarded-for': said } }, proxies)
  assert.deepEqual(from('203.0.113.9', '198.51.100.1'), { address: '203.0.113.9', viaProxy: false }) // a stranger's claim
  assert.deepEqual(from('::ffff:203.0.113.9', '198.51.100.1'), { address: '203.0.113.9', viaProxy: false })
  assert.deepEqual(from(undefined, '198.51.100.1'), { address: '', viaProxy: false })
  assert.deepEqual(from('10.0.0.5', '198.51.100.1'), { address: '198.51.100.1', viaProxy: true })
  assert.deepEqual(from('::ffff:10.0.0.5', '1.1.1.1, 198.51.100.1'), { address: '198.51.100.1', viaProxy: true }) // the rest is claimed
  assert.deepEqual(from('10.0.0.5', '1.1.1.1,198.51.100.1, 10.0.0.6'), { address: '198.51.100.1', viaProxy: true }) // through both
  for (const said of [undefined, '', 'unknown', '198.51.100.1, not-an-address', '10.0.0.6']) {
    assert.deepEqual(from('10.0.0.5', said), { address: '10.0.0.5', viaProxy: true }, String(said))
  }
})

test('limits count an IPv4 address, or the network of an IPv6 one', () => {
  assert.equal(plainAddress('fe80::1%eth0'), 'fe80::1')
  assert.equal(plainAddress('not an address'), null)
  assert.equal(countedAddress('203.0.113.9'), '203.0.113.9')
  for (const address of ['2001:db8:1:2::9', '2001:DB8:1:2:ffff:1:2:3', '2001:0db8:0001:0002::']) {
    assert.equal(countedAddress(address), '2001:db8:1:2:0:0:0:0/64', address)
  }
  assert.equal(countedAddress('2001:db8::9'), '2001:db8:0:0:0:0:0:0/64')
  assert.equal(countedAddress('::1'), '0:0:0:0:0:0:0:0/64')
  assert.equal(countedAddress('::2:3:4:5:6:7:8'), '0:2:3:4:0:0:0:0/64')
  assert.equal(countedAddress('::1:2:3:4:5:6.7.8.9'), '0:1:2:3:0:0:0:0/64')
  assert.notEqual(countedAddress('2001:db8:1:3::9'), countedAddress('2001:db8:1:2::9'))
  assert.deepEqual(networksOf('203.0.113.9'), ['203.0.113.0/24'])
  assert.deepEqual(networksOf('2001:db8:1:2f3::9'), ['2001:db8:1:0:0:0:0:0/48', '2001:db8:1:200:0:0:0:0/56'])
  assert.deepEqual(networksOf(''), []) // nobody's
})

test('whoever claims another address with each try waits all the same after five', async () => {
  const running = await startMonitorServer({ logins: createLogins({ viewers, clock: () => 0, checkPassword: quickCheck() }) })
  try {
    await doTimes(TRIES_BEFORE_WAITING, async (tries) => {
      assert.equal((await logIn(running.port, 'guess', WRONG, { via: `198.51.100.${tries}` })).status, 401)
    })
    const waiting = await logIn(running.port, 'guess', WRONG, { via: '198.51.100.99' })
    assert.equal(waiting.status, 429)
    assert.equal(waiting.headers['retry-after'], '60')
  } finally {
    await running.close()
  }
})

test('behind a named proxy a guesser waits alone, and cookies are for HTTPS only', async () => {
  const running = await startMonitorServer({ proxies: LOCAL_PROXY, logins: createLogins({ viewers, clock: () => 0, checkPassword: quickCheck() }) })
  try {
    await doTimes(TRIES_BEFORE_WAITING, async (tries) => {
      assert.equal((await logIn(running.port, 'ana', WRONG, { via: `1.1.1.${tries}, 198.51.100.7` })).status, 401)
    })
    assert.equal((await logIn(running.port, 'ana', PASSWORD, { via: '198.51.100.7' })).status, 429)
    const right = await logIn(running.port, 'ana', PASSWORD, { via: '198.51.100.8' })
    assert.equal(right.status, 204)
    const [session, browser] = right.headers['set-cookie']
    assert.match(session, /^__Host-monitor_session=[^;]+; HttpOnly; SameSite=Strict; Path=\/; Max-Age=\d+; Secure$/u) // no other host of the domain can set it
    assert.match(browser, /^__Secure-monitor_browser=[^;]+; .*; Secure$/u)
    const seen = (cookie) => rawRequest({ port: running.port, path: '/api/overview', headers: { Cookie: cookie } }).then((answer) => answer.status)
    const [, token] = session.split(';')[0].split('=')
    assert.equal(await seen(`__Host-monitor_session=${token}`), 200)
    assert.equal(await seen(`__Host-monitor_session=x; __Host-monitor_session=${token}; __Host-monitor_session=`), 200) // every one is tried
    assert.equal(await seen(`monitor_session=${token}`), 401)
  } finally {
    await running.close()
  }
})

test('wrong tries make an address wait for a minute from the first, and a right one takes back only itself', async () => {
  let now = 1000
  const logins = createLogins({ viewers, clock: () => now, checkPassword: quickCheck() })
  const right = (address = '10.0.0.1') => logins.logIn('ana', PASSWORD, { address })
  const guess = () => logins.logIn('ana', WRONG, { address: '10.0.0.1' })
  assert.deepEqual(await doTimes(TRIES_BEFORE_WAITING - 1, guess), Array(TRIES_BEFORE_WAITING - 1).fill(null))
  assert.ok((await right()).token) // the fifth, and it is right
  assert.equal(await guess(), null) // so there is one left, not five
  assert.deepEqual(await guess(), { wait: 60, full: false })
  now += 59 * 1000
  assert.deepEqual(await right(), { wait: 1, full: false })
  assert.ok((await right('10.0.0.2')).token)
  now += 1000
  assert.ok((await right()).token)
  await doTimes(TRIES_BEFORE_WAITING, guess)
  now -= 3600 * 1000 // the computer's clock was set back: nobody waits for an hour
  assert.ok((await right()).token)
})

test('a neighbour behind the same address uses up nobody\'s tries without naming their login, and has only so many', async () => {
  let now = 0
  const logins = createLogins({ viewers, clock: () => now, checkPassword: quickCheck() })
  const tried = async (count, addressOf) => {
    await doTimes(count, async (index) => {
      assert.equal(await logins.logIn(`guess${index}`, WRONG, { address: addressOf(index) }), null, String(index))
    })
  }
  await tried(TRIES_OF_ADDRESS - 1, () => '203.0.113.9')
  assert.ok((await logins.logIn('ana', PASSWORD, { address: '203.0.113.9' })).token)
  await tried(1, () => '203.0.113.9')
  assert.ok((await logins.logIn('ana', PASSWORD, { address: '203.0.113.9' })).wait) // a guesser at all logins stops here
  now += 60 * 1000
  await tried(TRIES_OF_NETWORK, (index) => `2001:db8:1:${index}::1`) // or in one network
  assert.ok((await logins.logIn('ana', PASSWORD, { address: '2001:db8:1:ffff::1' })).wait)
  assert.ok((await logins.logIn('ana', PASSWORD, { address: '2001:db8:2:ffff::1' })).token)
})

test('what can be no login or password is refused before anything is counted or checked', async () => {
  const asked = []
  const logins = createLogins({ viewers, clock: () => 0, checkPassword: quickCheck(asked) })
  const odd = [['ana', 7], ['ana', undefined], ['ana', 'eleven char'], ['ana', 'x'.repeat(MOST_PASSWORD_LENGTH + 1)], ['', WRONG], [7, WRONG], [undefined, WRONG], ['x'.repeat(MOST_LOGIN_LENGTH + 1), WRONG]]
  await inTurn([...odd, ...odd], async ([login, password]) => {
    assert.equal(await logins.logIn(login, password, { address: '10.0.0.1' }), null)
  })
  assert.equal(asked.length, 0)
  await logins.logIn('ana', 'x'.repeat(MOST_PASSWORD_LENGTH), { address: '10.0.0.1' })
  await logins.logIn('x'.repeat(MOST_LOGIN_LENGTH), 'twelve chars', { address: '10.0.0.1' })
  assert.equal(asked.length, 2)
  assert.ok((await logins.logIn('ana', PASSWORD, { address: '10.0.0.1' })).token)
})

test('however many addresses guess at a login, each gets less and the viewer still gets in', async () => {
  let now = 0
  const logins = createLogins({ viewers, clock: () => now, checkPassword: quickCheck() })
  await doTimes(3, async () => { // and it never adds up
    await inTurn(['ana', 'nobody'], async (login) => { // the same whether the login exists
      await doTimes(40, async (guesser) => {
        assert.equal(await logins.logIn(login, WRONG, { address: `10.0.1.${guesser}-${login}` }), null)
      })
      assert.ok((await logins.logIn(login, WRONG, { address: `10.0.1.39-${login}` })).wait > 0) // one try each now
    })
    assert.ok((await logins.logIn('ana', PASSWORD, { address: '10.0.0.9' })).token)
    now += 60 * 1000
  })
})

test('the fifth wrong try at a login, from wherever, is the last before each address has one', async () => {
  await inTurn([[TRIES_BEFORE_WAITING - 2, null], [TRIES_BEFORE_WAITING - 1, { wait: 60, full: false }]], async ([before, last]) => {
    const logins = createLogins({ viewers, clock: () => 0, checkPassword: quickCheck() })
    await doTimes(before, (guesser) => logins.logIn('ana', WRONG, { address: `10.0.1.${guesser}` }))
    assert.equal(await logins.logIn('ana', WRONG, { address: '10.0.0.1' }), null)
    assert.deepEqual(await logins.logIn('ana', WRONG, { address: '10.0.0.1' }), last)
  })
})

test('a check that takes longer than the minute leaves the limit as it is', async () => {
  let now = 0
  let finish
  const slow = new Promise((done) => {
    finish = done
  })
  const logins = createLogins({ viewers, clock: () => now, checkPassword: (password, ...rest) => (password === 'a slow password' ? slow : quickCheck()(password, ...rest)) })
  const late = logins.logIn('ana', 'a slow password', { address: '10.0.0.1' })
  now += 60 * 1000
  await logins.logIn('ben', WRONG, { address: '10.0.0.2' })
  finish(true)
  assert.ok((await late).token)
  await doTimes(TRIES_BEFORE_WAITING, async () => {
    assert.equal(await logins.logIn('ana', WRONG, { address: '10.0.0.1' }), null)
  })
  assert.ok((await logins.logIn('ana', PASSWORD, { address: '10.0.0.1' })).wait > 0)
})

test('a browser that logged in before gets in from an address where somebody guesses all the time', async () => {
  let now = 0
  const mine = new Map([...viewers, ['ben', hashPassword('a long password for ben')]])
  const asked = []
  const logins = createLogins({ viewers: mine, clock: () => now, checkPassword: quickCheck(asked) })
  const address = '10.0.0.1'
  const { browser } = await logins.logIn('ana', PASSWORD, { address })
  const guess = (extra = {}) => doTimes(TRIES_BEFORE_WAITING, () => logins.logIn('ana', WRONG, { address, ...extra }))
  await guess()
  assert.ok((await logins.logIn('ana', PASSWORD, { address })).wait > 0)
  assert.ok((await logins.logIn('ana', PASSWORD, { address, browsers: [browser] })).token)
  assert.deepEqual(asked.map((one) => one.known), [false, ...Array(TRIES_BEFORE_WAITING).fill(false), true])
  assert.deepEqual([asked[0].group, asked.at(-1).group], ['10.0.0.0/24', 'ana']) // where it waits its turn
  let heard = 0
  const whenKnown = () => {
    heard += 1
  }
  await logins.logIn('ana', PASSWORD, { address, browsers: ['x', browser], whenKnown }) // every cookie of the name is tried
  assert.equal(heard, 1)
  await logins.logIn('ana', PASSWORD, { address, browsers: ['x'], whenKnown })
  assert.equal(heard, 1)

  const [until, number, proof] = browser.split('.')
  await inTurn(['x', '', `${until}.${number}`, `${Number(until) + 1}.${number}.${proof}`, `${until}.${'A'.repeat(22)}.${proof}`, `${until}.${number}.${'A'.repeat(43)}`], async (forged) => {
    assert.ok((await logins.logIn('ana', PASSWORD, { address, browsers: [forged] })).wait > 0, forged)
  })
  await inTurn(['ben', 'nobody'], async (login) => { // it is ana's browser alone
    assert.equal(await logins.logIn(login, WRONG, { address, browsers: [browser] }), null)
    assert.equal(asked.at(-1).known, false)
  })
  await guess({ browsers: [browser] }) // a stolen one has its five tries, no more
  assert.ok((await logins.logIn('ana', PASSWORD, { address, browsers: [browser] })).wait > 0)

  now += (BROWSER_DAYS * 24 * 3600 * 1000) - 1
  await guess()
  assert.ok((await logins.logIn('ana', PASSWORD, { address, browsers: [browser] })).token)
  now += 1
  assert.ok((await logins.logIn('ana', PASSWORD, { address, browsers: [browser] })).wait > 0)

  const again = (await logins.logIn('ana', PASSWORD, { address: '10.0.0.2' })).browser
  assert.ok((await logins.logIn('ana', PASSWORD, { address, browsers: [again] })).token)
  mine.set('ana', hashPassword(PASSWORD)) // a new password_hash in monitor.conf forgets the browsers
  assert.ok((await logins.logIn('ana', PASSWORD, { address, browsers: [again] })).wait > 0)
})

test('the browser cookie of a login is taken by the login route', async () => {
  const running = await startMonitorServer({ logins: createLogins({ viewers, clock: () => 0, checkPassword: quickCheck() }) })
  try {
    const [cookie] = (await logIn(running.port, 'ana', PASSWORD)).headers['set-cookie'][1].split(';')
    await doTimes(TRIES_BEFORE_WAITING, () => logIn(running.port, 'ana', WRONG))
    assert.equal((await logIn(running.port, 'ana', PASSWORD)).status, 429)
    assert.equal((await logIn(running.port, 'ana', PASSWORD, { cookie })).status, 204)
  } finally {
    await running.close()
  }
})

test('many tries at once are counted before the first is answered, and those not checked are not counted', async () => {
  const waiting = []
  const checkPassword = () => new Promise((done) => {
    waiting.push(done)
  })
  const logins = createLogins({ viewers, clock: () => 0, checkPassword })
  const tries = Array.from({ length: 50 }, () => logins.logIn('ana', WRONG, { address: '10.0.0.1' }))
  assert.equal(waiting.length, TRIES_BEFORE_WAITING)
  waiting.forEach((done) => done(false))
  assert.deepEqual((await Promise.all(tries)).filter((said) => said?.wait).length, 45)

  let full = true
  const crowded = createLogins({ viewers, clock: () => 0, checkPassword: (...asked) => (full ? null : quickCheck()(...asked)) })
  await doTimes(TRIES_BEFORE_WAITING + 1, async () => {
    assert.deepEqual(await crowded.logIn('ana', PASSWORD, { address: '10.0.0.1' }), { wait: 5, full: true })
  })
  full = false
  assert.ok((await crowded.logIn('ana', PASSWORD, { address: '10.0.0.1' })).token)
})

test('logins that nobody looked at fill no memory: a viewer gets in after any number of them', async () => {
  let isFull = true
  const checkPassword = async (password) => (isFull ? null : password === PASSWORD)
  const logins = createLogins({ viewers, clock: () => 0, checkPassword })
  await doTimes(20001, async (count) => {
    assert.equal((await logins.logIn(`nobody ${count}`, WRONG, { address: '203.0.113.9' })).full, true)
  })
  isFull = false
  assert.ok((await logins.logIn('ana', PASSWORD, { address: '198.51.100.7' })).token)
})

test('an unknown login costs the same check as a known one', async () => {
  const asked = []
  const logins = createLogins({ viewers, clock: () => 0, checkPassword: quickCheck(asked) })
  await logins.logIn('ana', WRONG, { address: '10.0.0.1' })
  await logins.logIn('nobody', WRONG, { address: '10.0.0.2' })
  assert.deepEqual(asked.map((one) => isPasswordHash(one.stored)), [true, true])
  assert.notEqual(asked[1].stored, asked[0].stored)
  const agreeing = createLogins({ viewers, clock: () => 0, checkPassword: async () => true })
  assert.equal(await agreeing.logIn('nobody', 'x', { address: '10.0.0.1' }), null) // whatever the check says
})

// Sends raw text to the hub, from `localAddress`, and gives what it answers until the connection is closed or reset.
function talk(port, text, localAddress = '127.0.0.1') {
  return new Promise((done) => {
    const socket = connect({ port, host: '127.0.0.1', localAddress })
    let said = ''
    socket.setEncoding('utf8')
    socket.on('data', (part) => {
      said += part
    })
    socket.on('error', () => {}) // a reset ends it too: 'close' follows
    socket.on('close', () => done(said))
    socket.write(text)
  })
}

// The first lines of a POST that promises a body and sends only its beginning.
const begunPost = (path, key = TEST_KEY) =>
  `POST ${path} HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nAuthorization: Bearer ${key}\r\nContent-Length: 1000\r\n\r\n{`

test('a body that does not come is given up after its time, and the connection with it', async () => {
  const set = []
  const cleared = []
  const timers = {
    set: (act, milliseconds) => set.push({ act, milliseconds }),
    clear: (timer) => cleared.push(timer),
  }
  const running = await startMonitorServer({ timers, logins: createLogins({ viewers, clock: () => 0, checkPassword: quickCheck() }) })
  // Waits until the hub has set so many timers, or until `answer` came without.
  const began = async (count, answer) => {
    let isOver = false
    answer.then(() => {
      isOver = true
    })
    await waitUntil(() => set.length >= count || isOver, 'the timer of the body')
  }
  try {
    await inTurn(['/report', '/login'].entries(), async ([index, path]) => {
      const answer = talk(running.port, begunPost(path))
      await began(index + 1, answer)
      assert.equal(set[index].milliseconds, BODY_TIME_MS)
      set[index].act()
      assert.match(await answer, /^HTTP\/1\.1 408 [^]*Connection: close/iu, path)
    })
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 204)
    assert.ok(cleared.includes(3)) // a body that came in time has no timer left
  } finally {
    await running.close()
  }
})

test('a body whose sender goes away is over at once, and nothing listens on', async () => {
  await inTurn([['aborted', { aborted: true, body: null }], ['error', /gone/u]], async ([event, isOver]) => {
    const request = new EventEmitter()
    const cleared = []
    const reading = readRequestBody(request, 10, 1000, { set: () => 'timer', clear: (timer) => cleared.push(timer) })
    request.emit(event, new Error('gone'))
    await (event === 'error' ? assert.rejects(reading, isOver) : reading.then((received) => assert.deepEqual(received, isOver)))
    assert.deepEqual(cleared, ['timer'])
    assert.deepEqual(request.eventNames(), ['error'])
  })
})

test('a body past its limit is read to its end before the answer, up to a limit of that too, and nothing of it is kept', async () => {
  const over = { tooLarge: true, body: null }
  const begin = (parts) => {
    const request = new EventEmitter()
    request.paused = 0
    request.pause = () => {
      request.paused += 1
    }
    const hand = { answer: null, request, runOut: null }
    const clock = {
      set: (run) => {
        hand.runOut = run
      },
      clear: () => undefined,
    }
    hand.whole = readRequestBody(request, 10, 1000, clock).then((received) => {
      hand.answer = received
    })
    parts.forEach((size) => request.emit('data', Buffer.alloc(size)))
    return hand
  }
  const ended = begin([10, 1, (10 * READ_ON) - 11])
  await Promise.resolve()
  assert.deepEqual([ended.answer, ended.request.paused], [null, 0]) // the sender still writes
  ended.request.emit('end')
  await ended.whole
  assert.deepEqual(ended.answer, over)
  const endless = begin([10, (10 * READ_ON) - 9])
  await endless.whole
  assert.deepEqual([endless.answer, endless.request.paused], [over, 1])
  const slow = begin([11])
  slow.runOut()
  await slow.whole
  assert.deepEqual(slow.answer, over)
  const exact = begin([4, 6])
  exact.request.emit('end')
  await exact.whole
  assert.equal(exact.answer.body.length, 10)
})

test('without a key nothing of the body is waited for', async () => {
  const running = await startMonitorServer()
  try {
    assert.match(await talk(running.port, begunPost('/report', 'x'.repeat(40))), /^HTTP\/1\.1 403 [^]*Connection: close/iu)
  } finally {
    await running.close()
  }
})

test('a login has a size limit of its own', async () => {
  const asked = []
  const running = await startMonitorServer({ logins: createLogins({ viewers, clock: () => 0, checkPassword: quickCheck(asked) }) })
  try {
    const answer = await logIn(running.port, 'ana', 'x'.repeat(4096))
    assert.equal(answer.status, 400)
    assert.match(answer.body, /must not exceed 4096 bytes/u)
    assert.equal(asked.length, 0)
  } finally {
    await running.close()
  }
})

test('what the hub answers with data is kept by nobody on the way', async () => {
  const running = await startMonitorServer({ store: makeStubStore() })
  try {
    assert.equal((await rawRequest({ port: running.port, path: '/api/overview' })).headers['cache-control'], 'no-store')
  } finally {
    await running.close()
  }
})
