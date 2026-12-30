// The line password checks stand in: how many run and wait, and that nobody who asks without pause keeps the others out.
import assert from 'node:assert/strict'
import { connect } from 'node:net'
import test from 'node:test'

import { hashPassword, passwordMatches } from '../src/keys.mjs'
import { TRIES_BEFORE_WAITING, createLogins } from '../src/logins.mjs'
import { CHECKS_AT_ONCE, MOST_OF_ONE, MOST_WAITING, createPasswordChecks } from '../src/password-checks.mjs'
import { postReport, rawRequest, sampleStrataReport, startMonitorServer } from './support/helpers.mjs'
import { doTimes, nextTurn, settlePromises, waitUntil } from '../../client/tests/waiting.js'

const PASSWORD = 'a long password for ana'
const stored = hashPassword(PASSWORD)

// A line whose checks end when the test says so. `begun` holds the passwords looked at, `finish(n)` ends the nth.
function pretendLine(atOnce = 1) {
  const running = []
  const matches = (password) => new Promise((done, failed) => {
    running.push({ password, done, failed })
  })
  const check = createPasswordChecks({ matches, ...(atOnce && { atOnce }) })
  const said = new Map()
  const ask = (password, group, { known = false, signal } = {}) => check(password, 'hash', { known, group, signal }).then((answer) => said.set(password, answer))
  return {
    said,
    ask,
    running,
    begun: () => running.map((one) => one.password),
    // Ends one check, with a yes unless said otherwise, and lets the next begin.
    async finish(index, answer = true) {
      running[index].done(answer)
      await nextTurn()
    },
  }
}

test('a password is worked out beside the thread that answers', async () => {
  let isOver = false
  const answer = passwordMatches(PASSWORD, stored).then((right) => {
    isOver = true
    return right
  })
  await settlePromises(20) // what another thread works out cannot arrive before these are done; this one's own would have
  assert.equal(isOver, false)
  assert.equal(await answer, true)
})

test('only two are checked at once, and a check that fails makes place too', async () => {
  const line = pretendLine(0) // as many as the hub's own
  assert.equal(CHECKS_AT_ONCE, 2)
  for (const password of ['a', 'b', 'c']) {
    line.ask(password, 'one').catch(() => {})
  }
  assert.deepEqual(line.begun(), ['a', 'b'])
  line.running[1].failed(new Error('no memory'))
  await nextTurn()
  assert.deepEqual(line.begun(), ['a', 'b', 'c'])
  await line.finish(2, false)
  assert.equal(line.said.get('c'), false)
  const right = createPasswordChecks()
  assert.deepEqual(await Promise.all([right(PASSWORD, stored, { group: 'x' }), right('a wrong password', stored, { group: 'x' })]), [true, false])
})

test('networks take turns, however many one of them sends', async () => {
  const line = pretendLine()
  for (let count = 0; count < 5; count += 1) {
    line.ask(`flood${count}`, 'flood')
  }
  line.ask('ana', 'home')
  line.ask('ben', 'office')
  await doTimes(6, line.finish)
  assert.deepEqual(line.begun(), ['flood0', 'flood1', 'ana', 'ben', 'flood2', 'flood3', 'flood4'])
})

test('one network fills only its part of the line, and one that has nobody waiting takes a place of the fullest', async () => {
  const line = pretendLine()
  line.ask('running', 'first')
  for (let count = 0; count <= MOST_OF_ONE; count += 1) {
    line.ask(`0-${count}`, 'network0')
  }
  await nextTurn()
  assert.deepEqual([...line.said], [[`0-${MOST_OF_ONE}`, null]]) // one more than its part
  const networks = MOST_WAITING / MOST_OF_ONE
  for (let network = 1; network < networks; network += 1) {
    for (let count = 0; count < MOST_OF_ONE; count += 1) {
      line.ask(`${network}-${count}`, `network${network}`)
    }
  }
  await nextTurn()
  assert.equal(line.said.size, 1)
  line.ask('ana', 'home')
  await nextTurn()
  assert.deepEqual([...line.said.keys()].slice(1), [`0-${MOST_OF_ONE - 1}`]) // the last of the fullest gave way, not ana
  assert.equal(line.said.get(`0-${MOST_OF_ONE - 1}`), null)
  await doTimes(1 + MOST_WAITING, line.finish)
  assert.equal(line.running.length, 1 + MOST_WAITING) // who gave way is not looked at any more
  assert.equal(line.begun().includes(`0-${MOST_OF_ONE - 1}`), false)

  const even = pretendLine()
  even.ask('running', 'first')
  for (let network = 0; network < MOST_WAITING; network += 1) {
    even.ask(`${network}`, `network${network}`)
  }
  even.ask('late', 'late') // everybody has one: nobody gives way
  await nextTurn()
  assert.deepEqual([...even.said], [['late', null]])
  const nearly = pretendLine()
  nearly.ask('running', 'first')
  for (let network = 0; network < MOST_WAITING - 1; network += 1) {
    nearly.ask(`${network}`, `network${network}`)
  }
  nearly.ask('second', 'network0')
  nearly.ask('another', 'network1') // has one waiting: the two of network0 are no reason to give way
  nearly.ask('late', 'late')
  await nextTurn()
  assert.deepEqual([...nearly.said.keys()], ['another', 'second'])
})

test('a check is forgotten when nobody waits for its answer any more', async () => {
  const line = pretendLine()
  const gone = new AbortController()
  line.ask('running', 'one', { signal: gone.signal })
  line.ask('waits', 'one', { signal: gone.signal })
  line.ask('stays', 'one')
  gone.abort()
  await nextTurn()
  assert.equal(line.said.get('waits'), null)
  assert.equal(line.said.has('running'), false) // its work goes on, and its answer is still to come
  line.ask('late', 'one', { signal: gone.signal })
  await nextTurn()
  assert.equal(line.said.get('late'), null)
  await line.finish(0, false)
  assert.equal(line.said.get('running'), false)
  await line.finish(1)
  assert.deepEqual(line.begun(), ['running', 'stays'])
})

test('a wrong password counts though its sender hangs up while it is checked, and one that only waited does not', async () => {
  const running = []
  const checkPassword = createPasswordChecks({ matches: () => new Promise((done) => {
    running.push(done)
  }), atOnce: 1 })
  const logins = createLogins({ viewers: new Map([['ana', stored]]), clock: () => 0, checkPassword })
  const from = (address, signal) => logins.logIn('ana', 'a wrong password', { address, signal })
  await doTimes(TRIES_BEFORE_WAITING, async (count) => {
    const gone = new AbortController()
    const [checked, waited] = [from('203.0.113.7', gone.signal), from('198.51.100.7', gone.signal)]
    gone.abort()
    assert.equal((await waited).full, true)
    assert.equal(running.length, count + 1)
    running[count](false)
    assert.equal(await checked, null)
  })
  const refused = await from('203.0.113.7')
  assert.equal(refused.full, false) // told to wait, and nothing is worked out
  assert.equal(running.length, TRIES_BEFORE_WAITING)
  const other = from('198.51.100.7')
  assert.equal(running.length, TRIES_BEFORE_WAITING + 1)
  running.at(-1)(false)
  assert.equal(await other, null)
})

test('a right password whose sender hangs up while it is checked begins no session and counts as no wrong try', async () => {
  const running = []
  const checkPassword = createPasswordChecks({ matches: () => new Promise((done) => {
    running.push(done)
  }) })
  const logins = createLogins({ viewers: new Map([['ana', stored]]), clock: () => 0, checkPassword })
  await doTimes(TRIES_BEFORE_WAITING, async (count) => {
    const gone = new AbortController()
    const asked = logins.logIn('ana', 'the right password', { address: '203.0.113.7', signal: gone.signal })
    gone.abort()
    running[count](true)
    assert.deepEqual(await asked, { wait: 5, full: true })
  })
  const asked = logins.logIn('ana', 'the right password', { address: '203.0.113.7', signal: new AbortController().signal })
  running.at(-1)(true)
  assert.ok((await asked).token)
})

test('known browsers go first, one check at a time for each login, and every third turn is a stranger\'s', async () => {
  const line = pretendLine()
  line.ask('running', 'x')
  for (let count = 0; count < 4; count += 1) {
    line.ask(`stranger${count}`, 'x')
    line.ask(`ana${count}`, 'ana', { known: true })
  }
  await doTimes(8, line.finish)
  assert.deepEqual(line.begun(), ['running', 'ana0', 'stranger0', 'ana1', 'ana2', 'stranger1', 'ana3', 'stranger2', 'stranger3'])

  const two = pretendLine(2)
  two.ask('ana0', 'ana', { known: true })
  two.ask('ana1', 'ana', { known: true }) // waits although there is room
  two.ask('ben0', 'ben', { known: true })
  assert.deepEqual(two.begun(), ['ana0', 'ben0'])
  await two.finish(1)
  assert.deepEqual(two.begun(), ['ana0', 'ben0'])
  await two.finish(0)
  assert.deepEqual(two.begun(), ['ana0', 'ben0', 'ana1'])
  two.ask('ana2', 'ana') // a stranger's try at ana is not held back by hers
  assert.deepEqual(two.begun(), ['ana0', 'ben0', 'ana1', 'ana2'])

  const three = pretendLine(3)
  three.ask('stranger', 'ana')
  three.ask('ana0', 'ana', { known: true }) // nor hers by a stranger's
  assert.deepEqual(three.begun(), ['stranger', 'ana0'])
  three.ask('ana1', 'ana', { known: true })
  await three.finish(0)
  assert.deepEqual(three.begun(), ['stranger', 'ana0']) // the stranger's end is not the end of hers
})

test('a report is taken, and a viewer gets in from elsewhere, while the line of checks is full', async () => {
  const line = pretendLine(1)
  const checkPassword = createPasswordChecks({ matches: (password) => new Promise((done) => {
    line.running.push({ password, done })
  }), atOnce: 1 })
  const logins = createLogins({ viewers: new Map([['ana', stored]]), clock: () => 0, checkPassword })
  const running = await startMonitorServer({ logins, say: () => {} })
  const logIn = () => rawRequest({ port: running.port, method: 'POST', path: '/login', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ login: 'ana', password: PASSWORD }) })
  try {
    const waiting = [logIn(), logIn()]
    await waitUntil(() => line.running.length === 1, 'the first check')
    assert.equal((await postReport(running.port, sampleStrataReport())).status, 204)
    line.running[0].done(true)
    await waitUntil(() => line.running.length === 2, 'the second check')
    line.running[1].done(true)
    assert.deepEqual((await Promise.all(waiting)).map((answer) => answer.status), [204, 204])
  } finally {
    await running.close()
  }
})

test('a login whose sender goes away gives up its place and is not counted', async () => {
  const heard = []
  const checkPassword = (password, hash, { signal }) => new Promise((done) => {
    heard.push(signal)
    signal.addEventListener('abort', () => done(null))
  })
  const logins = createLogins({ viewers: new Map([['ana', stored]]), clock: () => 0, checkPassword })
  const running = await startMonitorServer({ logins, say: () => {} })
  try {
    await doTimes(TRIES_BEFORE_WAITING + 1, async (count) => {
      const socket = connect({ port: running.port, host: '127.0.0.1' })
      socket.on('error', () => {})
      const body = JSON.stringify({ login: 'ana', password: PASSWORD })
      socket.write(`POST /login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: ${body.length}\r\n\r\n${body}`)
      await waitUntil(() => heard.length > count, 'the check of the password')
      const over = new Promise((done) => {
        heard.at(-1).addEventListener('abort', done)
      })
      socket.destroy()
      await over
      await nextTurn()
    })
  } finally {
    await running.close()
  }
})
