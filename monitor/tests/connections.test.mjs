// What strangers' connections cannot do: take the places of the servers that report and of the viewers, or keep the hub busy
// with handshakes. The connections are pretended ones and the time is the test's own.
import assert from 'node:assert/strict'
import { EventEmitter } from 'node:events'
import { connect } from 'node:net'
import test from 'node:test'

import { createProxyList } from '../src/addresses.mjs'
import { BODY_TIME_MS, CONNECTION_LIMITS, MOST_KNOWN, REQUESTS_UNPROVEN, createOpenConnections, limitConnections } from '../src/connections.mjs'
import { hashPassword } from '../src/keys.mjs'
import { createLogins } from '../src/logins.mjs'
import { postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'

const HOUR = 3600 * 1000
// Small limits, so that a test can fill them. Nothing is refused for being new unless a test says so.
const LIMITS = { all: { open: 10 }, strangers: { open: 8, fresh: 1000 }, networks: [{ open: 6, fresh: 1000 }, { open: 5, fresh: 1000 }], address: { open: 3, fresh: 1000 }, known: { open: 4, fresh: 1000 } }

// A server whose connections a test makes: `arrive(address)` gives one, closed or not, from a port
// of its own unless it is given one; `taken` holds those the server got.
function pretendServer({ limits = LIMITS, proxies = createProxyList(['10.9.0.5']), encrypted = true } = {}) {
  const server = new EventEmitter()
  const taken = []
  const notes = []
  server.on('connection', (socket) => {
    socket.taken = true
    taken.push(socket)
  })
  const state = { now: 0 }
  const connections = limitConnections(server, { proxies, encrypted, limits, clock: () => state.now, note: (kind) => notes.push(kind) })
  let port = 0
  const arrive = (remoteAddress, remotePort = (port += 1)) => {
    const socket = Object.assign(new EventEmitter(), { remoteAddress, remotePort, localAddress: '10.0.0.1', localPort: 443, closed: false, taken: false })
    socket.destroy = () => {
      socket.closed = true
      socket.emit('close')
    }
    server.emit('connection', socket)
    return socket
  }
  const closedOf = (sockets) => sockets.map((socket) => socket.closed)
  const come = (count, address) => Array.from({ length: count }, (_, index) => arrive(typeof address === 'function' ? address(index) : address))
  // Shows something valid over a connection. The request's socket is another object, as it is over TLS.
  const prove = ({ remoteAddress, remotePort, localAddress, localPort }) => connections.prove({ socket: { remoteAddress, remotePort, localAddress, localPort } })
  const ask = ({ remoteAddress, remotePort, localAddress, localPort }) => connections.mayAsk({ socket: { remoteAddress, remotePort, localAddress, localPort } })
  return { server, taken, notes, state, arrive, come, closedOf, prove, ask, connections }
}

test('a full address closes its oldest connection without anything valid for a new one, and never a proven one', () => {
  const { arrive, come, closedOf, prove, notes, taken } = pretendServer({ limits: { ...LIMITS, known: LIMITS.address } })
  const held = come(3, '203.0.113.9')
  assert.deepEqual(notes, [])
  prove(held[0]) // the oldest showed a key
  assert.equal(arrive('::ffff:203.0.113.9').closed, false) // the same address
  assert.deepEqual(closedOf(held), [false, true, false])
  assert.deepEqual(notes, ['room'])
  const more = come(2, '203.0.113.9')
  assert.deepEqual(closedOf(more), [false, false])
  more.forEach(prove)
  const refused = arrive('203.0.113.9') // all three are proven
  assert.equal(refused.closed, true)
  assert.equal(taken.includes(refused), false) // before any TLS
  assert.equal(notes.at(-1), 'connections')
  held[0].destroy()
  assert.deepEqual(closedOf(come(2, '203.0.113.9')), [true, false]) // the first made place for the second
})

test('a network holds only its share, whatever addresses it has', () => {
  const four = pretendServer({ limits: { ...LIMITS, networks: [{ open: 4, fresh: 1000 }] } })
  const held = four.come(5, (index) => `203.0.113.${index}`)
  assert.deepEqual(four.closedOf(held), [true, false, false, false, false])
  assert.equal(four.arrive('203.0.114.1').closed, false)
  assert.equal(held[1].closed, false) // another network's place is its own

  const six = pretendServer()
  const small = six.come(6, (index) => `2001:db8:1:20${index}::1`) // one /56
  assert.deepEqual(six.closedOf(small), [true, ...Array(5).fill(false)])
  const wide = six.come(2, (index) => `2001:db8:1:${index + 3}00::1`) // the same /48
  assert.deepEqual(six.closedOf(small), [true, true, false, false, false, false])
  assert.deepEqual(six.closedOf(wide), [false, false])
})

test('strangers from everywhere leave the places of those who showed a key or logged in', () => {
  const { arrive, come, closedOf, prove, state } = pretendServer()
  const server = arrive('198.51.100.7')
  prove(server)
  server.destroy()
  const strangers = come(20, (index) => `203.0.${index}.1`)
  assert.equal(strangers.filter((socket) => !socket.closed).length, 8) // of ten
  const reports = come(2, '198.51.100.7')
  assert.deepEqual(closedOf(reports), [false, false])
  come(20, (index) => `203.1.${index}.1`)
  assert.deepEqual(closedOf(reports), [false, false]) // strangers close strangers
  state.now += HOUR
  const [later] = come(1, '198.51.100.7') // nothing valid for an hour: a stranger again
  come(20, (index) => `203.2.${index}.1`)
  assert.equal(later.closed, true)
})

test('only so many addresses stay known, the one that showed something longest ago is forgotten first', () => {
  const { arrive, prove } = pretendServer({ limits: { ...LIMITS, address: { open: 0, fresh: 1000 } } }) // strangers get no place
  const isKnown = (address) => {
    const socket = arrive(address)
    socket.destroy()
    return socket.taken
  }
  const show = (address) => prove({ remoteAddress: address })
  const addressOf = (index) => `198.${index >> 8}.${index & 255}.1`
  for (let index = 0; index < MOST_KNOWN; index += 1) {
    show(addressOf(index))
  }
  assert.deepEqual([0, 1, 2].map((index) => isKnown(addressOf(index))), [true, true, true]) // room for all of them
  show(addressOf(0)) // again, so it is the latest now
  show('203.0.113.1')
  assert.deepEqual([0, 1, 2].map((index) => isKnown(addressOf(index))), [true, false, true])
})

test('a connection that takes the address and port of one just closed is proven for itself', () => {
  const { arrive, come, prove, connections } = pretendServer()
  const first = arrive('203.0.113.9')
  first.destroy = () => {
    first.closed = true // its 'close' comes later
  }
  come(3, '203.0.113.9') // the first had to go
  assert.deepEqual([first.closed, connections.size], [true, 3])
  const second = arrive('203.0.113.9', first.remotePort) // one more had to go
  first.emit('close')
  assert.equal(connections.size, 3)
  prove(second)
  come(5, '203.0.113.9')
  assert.equal(second.closed, false)
  const gone = arrive('203.0.114.1')
  gone.destroy()
  assert.equal(connections.size, 4) // a known address may have four
})

test('nothing is kept of an address whose connections are gone', () => {
  const open = createOpenConnections()
  const [one, two] = [['a', 'all'], ['b', 'all']].map((groups) => ({ groups }))
  open.enter(one)
  open.enter(two)
  assert.equal(open.size, 3)
  open.leave(one)
  open.leave(one) // a second time changes nothing
  assert.deepEqual([open.size, open.countOf('a'), open.countOf('all')], [2, 0, 1])
  open.leave(two)
  assert.equal(open.size, 0)
})

test('all places full of strangers and proven ones still make room, and a full house of proven ones does not', () => {
  const { arrive, come, prove } = pretendServer({ limits: { ...LIMITS, strangers: { open: 10, fresh: 1000 } } })
  const proven = come(9, (index) => `198.51.${index}.1`)
  proven.forEach(prove)
  const stranger = arrive('203.0.113.1')
  const known = arrive('198.51.0.1')
  assert.deepEqual([stranger.closed, known.closed], [true, false])
  prove(known)
  assert.equal(arrive('198.51.1.1').closed, true)
  assert.equal(proven.some((socket) => socket.closed), false)
})

test('new connections are counted by address, network and all strangers for ten seconds, and refused before TLS', () => {
  const fresh = (address, network, strangers) => ({ limits: { all: { open: 1000 }, strangers: { open: 900, fresh: strangers }, networks: [{ open: 900, fresh: network }, { open: 900, fresh: network }], address: { open: 900, fresh: address }, known: { open: 900, fresh: 30 } } })
  const count = (sockets) => sockets.filter((socket) => !socket.closed).length
  const one = pretendServer(fresh(5, 100, 100))
  assert.equal(count(one.come(20, '203.0.113.9')), 5)
  assert.equal(one.taken.length, 5)
  assert.equal(one.notes.length, 15)
  one.state.now += 9999
  assert.equal(count(one.come(1, '203.0.113.9')), 0)
  one.state.now += 1
  assert.equal(count(one.come(6, '203.0.113.9')), 5)
  one.prove(one.taken[0])
  assert.equal(count(one.come(40, '203.0.113.9')), 30 - 5) // a known address has more
  assert.equal(count(pretendServer(fresh(5, 7, 100)).come(20, (index) => `203.0.113.${index}`)), 7)
  assert.equal(count(pretendServer(fresh(5, 7, 100)).come(20, (index) => `2001:db8:1:${index}00::1`)), 7)
  const crowd = pretendServer(fresh(5, 7, 9))
  crowd.prove(crowd.arrive('198.51.100.7'))
  assert.equal(count(crowd.come(20, (index) => `203.0.${index}.1`)), 8) // and the one before
  assert.equal(count(crowd.come(3, '198.51.100.7')), 3) // strangers' haste is not theirs
  assert.equal(count(crowd.come(12, '10.9.0.5')), 12) // nor a named proxy's
})

test('when no more addresses can be counted, a new one is refused until the count ends', () => {
  const wide = { open: 100000, fresh: 100000 }
  const { come, closedOf, state } = pretendServer({ limits: { all: wide, strangers: wide, networks: [wide, wide], address: wide, known: wide } })
  const crowd = come(10000, (index) => `198.${index >> 8}.${index & 255}.1`) // two counts each, the address and its network
  assert.deepEqual([crowd[0].closed, crowd.at(-1).closed], [false, true]) // all strangers together have one of the 20,000
  state.now += 10000
  assert.deepEqual(closedOf(come(1, '203.0.113.9')), [false])
})

test('a named proxy brings many people: its connections count as strangers until they show something', () => {
  const { arrive, come, closedOf, prove } = pretendServer()
  const held = come(8, '10.9.0.5')
  assert.deepEqual(closedOf(held), Array(8).fill(false))
  prove(held[0])
  const more = come(2, '10.9.0.5')
  assert.deepEqual(closedOf([...held, ...more]), [false, true, true, ...Array(7).fill(false)])
  const other = arrive('10.9.0.5')
  come(8, '10.9.0.5')
  assert.equal(other.closed, true) // one viewer's session does not make the proxy a known address
})

test('a connection that shows nothing valid ends with its first request too many, a proven one and a proxy go on', () => {
  const { arrive, ask, prove, notes, connections } = pretendServer()
  const askOften = (socket, count) => Array.from({ length: count }, () => ask(socket)).filter(Boolean).length
  const stranger = arrive('203.0.113.9')
  stranger.destroy = () => {
    stranger.closed = true // and says so later, as a real one does
  }
  assert.equal(askOften(stranger, REQUESTS_UNPROVEN), REQUESTS_UNPROVEN)
  assert.deepEqual([stranger.closed, notes], [false, []])
  assert.equal(askOften(stranger, 100), 0) // what it had sent already is still read
  assert.deepEqual([stranger.closed, notes, connections.size], [true, ['requests'], 0])
  const viewer = arrive('198.51.100.7')
  assert.equal(askOften(viewer, REQUESTS_UNPROVEN), REQUESTS_UNPROVEN)
  prove(viewer)
  const besides = arrive('198.51.100.7') // of the viewer's address, and has shown nothing itself
  assert.equal(askOften(viewer, 1000), 1000)
  assert.equal(askOften(besides, 1000), REQUESTS_UNPROVEN)
  assert.equal(askOften(arrive('10.9.0.5'), 1000), 1000)
  assert.equal(viewer.closed, false)
})

// Opens a connection that sends nothing; `over` says that the hub closed it.
function holdConnection(port) {
  const socket = connect({ port, host: '127.0.0.1' })
  const over = new Promise((done) => {
    socket.on('close', done)
  })
  socket.on('error', () => {}) // a reset ends it too: 'close' follows
  return { socket, over, open: new Promise((done) => {
    socket.on('connect', done)
  }) }
}

test('a hundred thousand requests sent behind one another do not keep the hub from others', async () => {
  let looked = 0
  const logins = { any: true, sessionOf: () => {
    looked += 1
    return null
  } }
  const running = await startMonitorServer({ logins, say: () => {} })
  try {
    const flood = holdConnection(running.port)
    await flood.open
    flood.socket.resume()
    flood.socket.write('GET / HTTP/1.1\r\nHost: a\r\n\r\n'.repeat(100000))
    await flood.over
    assert.equal(looked, REQUESTS_UNPROVEN)
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 204)
  } finally {
    await running.close()
  }
})

test('a connection without an address is closed, and the numbers of the hub fit together', async () => {
  const { arrive, taken } = pretendServer()
  assert.equal(arrive(undefined).closed, true)
  assert.equal(taken.length, 0)
  const running = await startMonitorServer()
  try {
    assert.ok(running.server.maxConnections > CONNECTION_LIMITS.all.open) // the hub makes room before Node refuses
    assert.ok(CONNECTION_LIMITS.strangers.open < CONNECTION_LIMITS.all.open)
    assert.ok(CONNECTION_LIMITS.networks.every(({ open }) => open * 5 < CONNECTION_LIMITS.strangers.open + open))
    assert.ok(CONNECTION_LIMITS.known.open > 200) // a front door's databases
    const { headersTimeout, requestTimeout, connectionsCheckingInterval, timeout } = running.server
    assert.deepEqual([headersTimeout, requestTimeout, connectionsCheckingInterval, timeout], [10000, 30000, 5000, 60000])
    assert.ok(BODY_TIME_MS < requestTimeout) // so that a slow body is told so
  } finally {
    await running.close()
  }
})

test('a real hub closes the silent ones for a report, a login and a page, and remembers who they are', async () => {
  const PASSWORD = 'a long password for ana'
  const limits = { ...LIMITS, all: { open: 2 }, strangers: { open: 2, fresh: 1000 }, known: { open: 2, fresh: 1000 } }
  const logins = createLogins({ viewers: new Map([['ana', hashPassword(PASSWORD)]]) })
  const running = await startMonitorServer({ logins, connectionLimits: limits, say: () => {} })
  const { port } = running
  // Two silent connections fill the hub; `ask` gets in all the same, and the oldest had to go.
  const askWhileFull = async (ask) => {
    const oldest = holdConnection(port)
    await oldest.open // one after the other: two made at once may reach the hub in either order
    await holdConnection(port).open
    const answer = await ask()
    await oldest.over
    return answer
  }
  try {
    assert.equal((await askWhileFull(() => postReport(port, sampleStrataReport()))).status, 204)
    const logIn = () => rawRequest({ port, method: 'POST', path: '/login', headers: { Host: 'localhost', 'Content-Type': 'application/json' }, body: JSON.stringify({ login: 'ana', password: PASSWORD }) })
    const right = await askWhileFull(logIn)
    assert.equal(right.status, 204)
    const [Cookie] = right.headers['set-cookie'][0].split(';')
    assert.equal((await askWhileFull(() => rawRequest({ port, path: '/api/overview', headers: { Host: 'localhost', Cookie } }))).status, 200)
  } finally {
    await running.close()
  }
})

test('a request that shows a key, a session or a known browser proves its connection, and nothing else does', async () => {
  const PASSWORD = 'a long password for ana'
  const checkPassword = async (password) => password === PASSWORD
  const viewers = new Map([['ana', hashPassword(PASSWORD)]])
  // Whether one kept connection outlives a second one from the same address after `request` was sent over it.
  const outlives = async (headersOf, { method = 'GET', path, body = '' }) => {
    const logins = createLogins({ viewers, checkPassword })
    const running = await startMonitorServer({ logins, connectionLimits: { ...LIMITS, all: { open: 1 }, strangers: { open: 1, fresh: 1000 }, known: { open: 1, fresh: 1000 } }, say: () => {} })
    const { token, browser } = await logins.logIn('ana', PASSWORD, { address: '127.0.0.1' })
    const kept = connect({ port: running.port, host: '127.0.0.1' })
    const over = new Promise((done) => {
      kept.on('close', () => done(false))
    })
    kept.on('error', () => {})
    try {
      const answered = new Promise((done) => {
        kept.once('data', done)
      })
      kept.write(`${method} ${path} HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: ${Buffer.byteLength(body)}\r\n${headersOf({ token, browser })}\r\n${body}`)
      await answered
      const second = holdConnection(running.port)
      return await Promise.race([over, second.over.then(() => true)]) // the one or the other had to go
    } finally {
      kept.destroy()
      await running.close()
    }
  }
  const wrong = { method: 'POST', path: '/login', body: JSON.stringify({ login: 'ana', password: 'a wrong password' }) }
  assert.equal(await outlives(({ token }) => `Cookie: monitor_session=${token}\r\n`, { path: '/api/overview' }), true)
  assert.equal(await outlives(() => 'Cookie: monitor_session=x\r\n', { path: '/api/overview' }), false)
  assert.equal(await outlives(() => '', { path: '/login' }), false)
  assert.equal(await outlives(({ browser }) => `Cookie: monitor_browser=${browser}\r\n`, wrong), true)
  assert.equal(await outlives(() => '', wrong), false)
  assert.equal(await outlives(() => '', { ...wrong, body: JSON.stringify({ login: 'ana', password: PASSWORD }) }), true)
  assert.equal(await outlives(() => 'Authorization: Bearer test-report-key-0123456789-abcdefghijklmnop\r\n', { method: 'POST', path: '/report', body: JSON.stringify(sampleStrataReport()) }), true)
  assert.equal(await outlives(() => `Authorization: Bearer ${'x'.repeat(40)}\r\nConnection: keep-alive\r\n`, { method: 'GET', path: '/report' }), false)
})

test('a hub without encryption of its own takes connections from this computer and the named proxies alone', async () => {
  const closed = (address, settings) => pretendServer(settings).arrive(address).closed
  assert.equal(closed('127.0.0.1', { encrypted: false }), false)
  assert.equal(closed('10.0.0.7', { encrypted: false }), true)
  assert.equal(closed('10.9.0.5', { encrypted: false }), false)
  assert.equal(closed('10.0.0.7', { encrypted: true }), false)
  const said = []
  const running = await startMonitorServer({ say: (line) => said.push(line) })
  const from = (localAddress) => new Promise((done) => {
    const socket = connect({ port: running.port, host: '127.0.0.1', localAddress }, () => socket.write('GET /missing HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n'))
    let answer = ''
    socket.on('data', (part) => {
      answer += part
    })
    socket.on('error', () => {})
    socket.on('close', () => done(answer))
  })
  try {
    assert.match(await from('127.0.0.1'), /^HTTP\/1\.1 404/u)
    assert.equal(await from('127.0.0.3'), '') // any other address stands for another computer here
    assert.match(said[0], /from 127\.0\.0\.3 was closed: without tls_certificate/u)
  } finally {
    await running.close()
  }
})
