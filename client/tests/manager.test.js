// The database manager's questions to the server: the pass, the pieces of a backup, and what a refusal reads like.
import assert from 'node:assert/strict'
import test from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { canBeStopped, linkTo, longestText, nextPiece, openManager, saveBackup, withTheNewOne } = await import('../src/databases/manager.js')

// A server that gives these answers one after the other, and keeps what it was asked.
function pretend(...answers) {
  const asked = []
  const request = async (path, options) => {
    asked.push({ path, ...options })
    const { status = 200, body = {} } = answers.shift() || {}
    return { ok: status < 400, status, json: async () => body }
  }
  return { asked, request }
}

test('the pass goes along once there is one, and the password only where it is asked for', async () => {
  const { asked, request } = pretend({ body: { pass: 'p' } }, { body: { databases: [] } }, { body: { work: {} } })
  const manager = openManager(request)
  await manager.enter('secret')
  await manager.list()
  await manager.change('remove', { database: 'a', name: 'a', master: 'secret' })
  assert.deepEqual(asked.map((one) => [one.method, one.path, one.headers.Authorization]), [
    ['POST', '/api/databases/enter', undefined],
    ['GET', '/api/databases', 'Bearer p'],
    ['POST', '/api/databases/remove', 'Bearer p'],
  ])
  assert.equal(asked[1].body, undefined)
  assert.ok(!asked.some((one) => one.path.includes('secret')))
})

test('a refusal says why; a server that is away and one that answers with no JSON say so too', async () => {
  const { request } = pretend({ status: 403, body: { error: { message: 'not this one', name: 'WrongMasterPassword' } } })
  await assert.rejects(openManager(request).enter('x'), { message: 'not this one', status: 403, kind: 'WrongMasterPassword' })
  await assert.rejects(openManager(() => Promise.reject(new Error('gone'))).list(), { status: 0 })
  await assert.rejects(openManager(async () => ({ ok: false, status: 502, json: () => Promise.reject(new Error('no JSON')) })).list(), { status: 502 })
})

test('a backup is sent piece by piece, each from where the server has it', async () => {
  const { asked, request } = pretend({ body: { id: 'u', piece: 4 } }, { body: { received: 4 } }, { body: { received: 8 } }, { body: { received: 10 } })
  const told = []
  assert.equal(await openManager(request).send(new Blob(['0123456789']), (done, of) => told.push([done, of])), 'u')
  assert.deepEqual(asked.slice(1).map((one) => one.path), ['/api/databases/upload/u/0', '/api/databases/upload/u/4', '/api/databases/upload/u/8'])
  assert.deepEqual(await Promise.all(asked.slice(1).map((one) => one.body.text())), ['0123', '4567', '89'])
  assert.deepEqual(told, [[0, 10], [4, 10], [8, 10]])
  assert.deepEqual(nextPiece(10, 10, 4), [10, 10])
})

test('a backup is fetched with a word asked for with the pass, sent in a form: it is in no address (556)', async () => {
  const { asked, request } = pretend({ body: { pass: 'p' } }, { body: { word: 'once' } })
  const manager = openManager(request)
  await manager.enter('secret')
  assert.equal(await manager.backupWord(), 'once')
  assert.deepEqual([asked[1].method, asked[1].path, asked[1].headers.Authorization], ['POST', '/api/databases/word', 'Bearer p'])
  const done = []
  const page = {
    createElement: (tag) => ({
      tag,
      held: [],
      append(one) {
        this.held.push(one)
      },
      submit() {
        done.push(['submit', this])
      },
      remove() {
        done.push(['remove', this])
      },
    }),
    body: { append: (one) => done.push(['append', one]) },
  }
  saveBackup('once', page)
  assert.deepEqual(done.map(([what]) => what), ['append', 'submit', 'remove'])
  const [, [, form]] = done
  assert.deepEqual([form.tag, form.method, form.action, form.hidden], ['form', 'POST', '/api/databases/fetch', true])
  assert.deepEqual(form.held.map((one) => [one.type, one.name, one.value]), [['hidden', 'word', 'once']])
})

test('the work under way is asked to stop with the pass, and only where that can be done', async () => {
  const { asked, request } = pretend({ body: { pass: 'p' } }, { body: { stopping: true } }, { status: 409, body: { error: { message: 'nothing is being done' } } })
  const manager = openManager(request)
  await manager.enter('secret')
  await manager.stop()
  assert.deepEqual([asked[1].method, asked[1].path, asked[1].headers.Authorization], ['POST', '/api/databases/stop', 'Bearer p'])
  await assert.rejects(manager.stop(), { status: 409 })
  assert.deepEqual(['restore', 'backup', 'create', 'duplicate', 'remove', 'other'].map((what) => canBeStopped({ what, going: true })), [true, true, true, true, false, false])
  assert.equal(canBeStopped({ what: 'restore', done: 1, of: 2 }), false) // it is still being sent
  assert.equal(canBeStopped(null), false)
})

test('a restore says when it is given up at the latest, and nothing else does', () => {
  assert.equal(longestText({ what: 'restore', longest: 259_200 }), 'Given up after 72 hours at the latest')
  assert.equal(longestText({ what: 'restore', longest: 7200 }), 'Given up after 2 hours at the latest')
  assert.equal(longestText({ what: 'restore', longest: 7139 }), 'Given up after 119 minutes at the latest')
  assert.equal(longestText({ what: 'restore', longest: 1 }), 'Given up after 1 minutes at the latest')
  assert.deepEqual([{ longest: 0 }, { what: 'backup' }, null].map(longestText), ['', '', ''])
})

test('the database being made is drawn beside the others, and each opens at its own address', () => {
  const there = [{ name: 'a' }]
  assert.equal(withTheNewOne(there, null), there)
  assert.equal(withTheNewOne(there, { name: 'a' }), there)
  assert.equal(withTheNewOne(there, { what: 'other', name: '' }), there)
  assert.deepEqual(withTheNewOne(there, { name: 'b' }).map((one) => one.name), ['a', 'b'])
  assert.equal(linkTo('a.localhost', { protocol: 'http:', port: '8700' }), 'http://a.localhost:8700/')
  assert.equal(linkTo('a.example.com', { protocol: 'https:', port: '' }), 'https://a.example.com/')
  assert.equal(linkTo('', { protocol: 'https:', port: '' }), '')
})
