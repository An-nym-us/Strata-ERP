// Coming back from a mail provider's page (client/src/sign-in.js).
import assert from 'node:assert/strict'
import test from 'node:test'
import { RUNNING_ADDRESSES } from './running-addresses.js'
import { inTurn } from '../src/shared/in-turn.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { broughtBack, leaveFor, pageIn, takeBroughtBack } = await import('../src/chatter/sign-in.js')
const { state } = await import('../src/shared/store.js')

test('what somebody comes back with is read from the address, and only when a sign-in put it there', () => {
  assert.deepEqual(broughtBack('?code=a%2Fb&state=s&scope=x'), { state: 's', code: 'a/b', refused: false })
  assert.deepEqual(broughtBack('?error=access_denied&state=s'), { state: 's', code: '', refused: true })
  assert.deepEqual(broughtBack('?error=access_denied&error_description=No+thanks&state=s'), { state: 's', code: '', refused: true }) // none of its words are kept
  for (const other of ['', '?code=a', '?state=s', '?debug=1']) {
    assert.equal(broughtBack(other), null)
  }
})

// As much of a browser's tab as leaving and coming back use: what it keeps for itself, its address and its history.
function tabAt(search) {
  const kept = new Map()
  const tab = {
    sessionStorage: { getItem: (key) => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value), removeItem: (key) => kept.delete(key) },
    location: { search, pathname: '/', hash: '#/home', assign: (page) => tab.went.push(page) },
    history: { state: 7, replaceState: (entry, title, address) => tab.shown.push([entry, address]) },
    went: [],
    shown: [],
  }
  return tab
}

const PAGE = 'https://provider.example/in'
const answerWith = (question) => JSON.stringify({ type: 'ir.actions.act_url', url: PAGE, question })

test('an address says something only in the tab that left for a provider, once; a link from elsewhere says nothing', async () => {
  const stranger = tabAt('?state=s&error=x&error_description=Call+this+number')
  assert.equal(takeBroughtBack(stranger), null)
  assert.deepEqual(stranger.shown, [[7, '/#/home']], 'it is gone from the address all the same')
  const tab = tabAt('?state=s&error=x&error_description=Call+this+number')
  await leaveFor(answerWith(''), tab)
  assert.deepEqual(tab.went, [PAGE])
  assert.deepEqual(takeBroughtBack(tab), { state: 's', code: '', refused: true, from: '/home' })
  assert.equal(takeBroughtBack(tab), null, 'it counts once')
  // Coming back without an answer ends it as well, and leaves the address as it is.
  const back = tabAt('')
  await leaveFor(answerWith(''), back)
  assert.equal(takeBroughtBack(back), null)
  assert.deepEqual(back.shown, [])
  back.location.search = '?state=s&code=c'
  assert.equal(takeBroughtBack(back), null)
})

test('who comes back is taken where they left from, and to the front page when that is no place in Strata', async () => {
  await Promise.all([['#/a/26/28?m=1', '/a/26/28?m=1'], ['', '/'], ['#elsewhere', '/']].map(async ([left, from]) => {
    const tab = tabAt('?state=s&code=c')
    tab.location.hash = left
    await leaveFor(answerWith(''), tab)
    assert.equal(takeBroughtBack(tab).from, from)
  }))
})

test('an answer sends the person to an encrypted page, and nowhere else', () => {
  assert.equal(pageIn('{"type":"ir.actions.act_url","url":"https://provider.example/in?a=1"}'), 'https://provider.example/in?a=1')
  for (const other of [...RUNNING_ADDRESSES.map((url) => JSON.stringify({ type: 'ir.actions.act_url', url })), '{"type":"else","url":"https://x.example"}', 'It works', '', true, undefined]) {
    assert.equal(pageIn(other), '', other)
  }
})

test('somebody leaves at once, unless the server asks first and they say no: then nothing brought back counts either', async () => {
  const tab = tabAt('?state=s&code=c')
  assert.equal(await leaveFor(answerWith(''), tab), true)
  assert.equal(tab.went.length, 1)
  assert.ok(takeBroughtBack(tab))
  await inTurn([false, true], async (said) => {
    const left = leaveFor(answerWith('Go on to provider.example? It is sent to one.example.'), tab)
    assert.deepEqual([state.question.title, state.question.text], ['Go on to provider.example?', 'It is sent to one.example.'])
    assert.equal(tab.went.length, 1)
    state.question.reply(said)
    assert.equal(await left, said)
    assert.equal(takeBroughtBack(tab) !== null, said)
  })
  assert.deepEqual(tab.went, [PAGE, PAGE])
})
