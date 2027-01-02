// Unit tests of how the client follows the server's sessions: who is logged in, what each
// refusal means for the screens, and that nothing of a session is kept in the browser.
// The server is played by a function; there is no browser.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { rememberValues } from './waiting.js'

// What the client keeps in the browser, to see that no password or session ever goes there.
const kept = new Map()
Object.defineProperty(globalThis, 'localStorage', {
  configurable: true,
  value: { getItem: (key) => (kept.has(key) ? kept.get(key) : null), setItem: (key, value) => kept.set(key, String(value)) },
})

let server = () => [500, null] // (method, path, body) -> [status, answer], or a promise of it
const asked = []
let headersSent = {}
globalThis.fetch = async (url, options) => {
  asked.push(`${options.method} ${url}`)
  headersSent = options.headers
  const [status, data] = await server(options.method, url, options.body ? JSON.parse(options.body) : undefined)
  return { ok: status >= 200 && status < 300, status, json: async () => data }
}

const { api, session } = await import('../src/server/api.js')
const { begin, changePassword, loadViews, logIn, logOut, state, sure } = await import('../src/shared/store.js')
const { problemText } = await import('../src/shared/texts.js')

const refusal = (status, code, message = 'refused') => [status, { error: { message, code } }]
// A server with one user, ada, whose password is "correct horse".
function oneUser({ mustChange = false } = {}) {
  let inside = false
  let must = mustChange
  return (method, path, body) => {
    if (path === '/api/session/login') {
      inside = body.login === 'ada' && body.password === 'correct horse'
      return inside ? [200, { uid: 7, must_change_password: must }] : refusal(401, 'wrong_login', 'Wrong login or password')
    }
    if (path === '/api/session/logout') {
      inside = false
      return [200, {}]
    }
    if (!inside) {
      return refusal(401, 'login_required')
    }
    if (path === '/api/session') {
      return [200, { uid: 7, login: 'ada', name: 'Ada', must_change_password: must }]
    }
    if (path === '/api/session/password') {
      if (must ? 'old' in body : body.old !== 'correct horse') {
        return refusal(422, 'wrong_password')
      }
      if (body.new.length < 8) {
        return refusal(422, 'weak_password', 'a password has 8 characters or more')
      }
      must = false
      return [200, { uid: 7, must_change_password: false }]
    }
    if (must) {
      return refusal(403, 'password_change_required')
    }
    return path === '/api' ? [200, { languages: ['fr'] }] : path === '/api/menus' ? [200, [{ id: 1, name: 'Sales', children: [] }]] : path === '/api/screens' ? [200, [{ tag: 'map', name: 'Map' }]] : [200, { ids: [] }]
  }
}

test('with no one logged in the client asks who it is and nothing more', async () => {
  server = oneUser()
  await begin()
  assert.equal(session.asked, true)
  assert.equal(session.user, null)
  assert.equal(state.ready, false)
  assert.deepEqual(asked, ['GET /api/session'])
})

test('a wrong password logs no one in, and the reason reads in the language chosen', async () => {
  server = oneUser()
  const failure = await logIn('ada', 'a guess').then(
    () => null,
    (problem) => problem,
  )
  assert.equal(failure.status, 401)
  assert.equal(failure.code, 'wrong_login')
  assert.equal(session.user, null)
  assert.equal(problemText(failure), 'Wrong login or password.')
  assert.equal(problemText({ code: 'busy', message: 'x' }), 'Too many attempts are waiting. Try again in a moment.')
  // A reason the client has no words for is the server's own sentence.
  assert.equal(problemText({ code: 'weak_password', message: 'a password has 8 characters or more' }), 'a password has 8 characters or more')
})

test('a login reads who it is and the menu, and keeps nothing of it in the browser', async () => {
  server = oneUser()
  asked.length = 0
  await logIn('ada', 'correct horse')
  assert.equal(session.user.name, 'Ada')
  assert.equal(state.ready, true)
  assert.equal(state.menus.length, 1)
  assert.equal(state.ownScreens[0].tag, 'map')
  assert.deepEqual(asked, ['POST /api/session/login', 'GET /api/session', 'GET /api', 'GET /api/menus', 'GET /api/screens'])
  assert.ok(!asked.join(' ').includes('correct')) // the password travels in the body, never in an address
  assert.ok(![...kept.keys(), ...kept.values()].some((text) => /correct|session|ada/iu.test(text)))
})

test('a session that ended brings the login screen back', async () => {
  server = () => refusal(401, 'login_required')
  await assert.rejects(api.model('res.partner', 'search', {}), { status: 401, code: 'login_required' })
  assert.equal(session.user, null)
})

test('a "not logged in" that comes late, to a question of the login before, leaves the next one in (943)', async () => {
  server = oneUser()
  await logIn('ada', 'correct horse')
  const late = Promise.withResolvers()
  server = () => late.promise
  const question = api.model('res.partner', 'search', {})
  server = oneUser()
  await logOut()
  await logIn('ada', 'correct horse')
  late.resolve(refusal(401, 'login_required'))
  await assert.rejects(question, { status: 401, code: 'login_required' })
  assert.equal(session.user.name, 'Ada')
})

test('a user who must choose a new password sees no menu until they have', async () => {
  server = oneUser({ mustChange: true })
  asked.length = 0
  await logIn('ada', 'correct horse')
  assert.equal(session.user.must_change_password, true)
  assert.equal(state.ready, false)
  assert.ok(!asked.includes('GET /api/menus') && !asked.includes('GET /api/screens'))
  await assert.rejects(changePassword('', 'short'), { code: 'weak_password' })
  assert.equal(state.ready, false)
  await changePassword('', 'long enough now') // the old one is not asked, nor sent
  assert.equal(session.user.must_change_password, false)
  assert.equal(state.ready, true)
  // From the user menu it is.
  await assert.rejects(changePassword('', 'another long one'), { code: 'wrong_password' })
  await assert.rejects(changePassword('not it', 'another long one'), { code: 'wrong_password' })
  await changePassword('correct horse', 'another long one')
})

test('the server asking for a new password in the middle of work shows that screen', async () => {
  assert.equal(session.user.must_change_password, false)
  server = () => refusal(403, 'password_change_required')
  await assert.rejects(api.model('res.partner', 'search', {}), { status: 403 })
  assert.equal(session.user.must_change_password, true)
  // Any other refusal (a record the user may not see) changes nothing about the session.
  session.user.must_change_password = false
  server = () => refusal(403, '')
  await assert.rejects(api.model('res.partner', 'read', { ids: [1] }), { status: 403 })
  assert.equal(session.user.must_change_password, false)
})

test('a screen offers only what the server said the user may do, and nothing when it said nothing', async () => {
  const answer = (may) => () => [200, { model: 't.thing', views: {}, fields: [{ name: 'name', type: 'char' }], ...(may ? { may } : {}) }]
  server = answer({ create: true, write: false, unlink: false })
  assert.deepEqual((await loadViews('t.thing', [[false, 'list']])).may, { create: true, write: false, unlink: false })
  server = answer(null)
  assert.deepEqual((await loadViews('t.other', [[false, 'list']])).may, { create: false, write: false, unlink: false })
  // Only a plain yes counts.
  server = answer({ create: 'yes', write: 1, unlink: true })
  assert.deepEqual((await loadViews('t.third', [[false, 'list']])).may, { create: false, write: false, unlink: true })
})

test('logging out forgets what was read for the user', async () => {
  server = oneUser()
  await logIn('ada', 'correct horse')
  state.names = { 'res.partner': { 4: 'Someone' } }
  await logOut()
  assert.equal(session.user, null)
  assert.equal(state.ready, false)
  assert.deepEqual(state.menus, [])
  assert.deepEqual(state.names, {})
})

test('a question asks its first sentence large, and answers whether to go on', async () => {
  const decided = sure('Delete this record? This cannot be undone.', 'Delete', true)
  const { title, text, go, hard, reply } = state.question
  assert.deepEqual([title, text, go, hard], ['Delete this record?', 'This cannot be undone.', 'Delete', true])
  reply(false)
  assert.equal(await decided, false)
  assert.equal(state.question, null)
  const again = sure('Take it away?', 'Go on')
  assert.equal(state.question.text, '')
  state.question.reply(true)
  assert.equal(await again, true)
})

test('what a window asks by itself says so, and what a person asks does not', async () => {
  const putBack = rememberValues(globalThis, 'fetch')
  const sent = []
  globalThis.fetch = async (url, { headers }) => {
    sent.push(headers['Asked-By-Itself'])
    return { ok: true, status: 200, json: async () => ({ result: 1 }) }
  }
  await api.call('mail.notification', [], 'systray', [], true)
  await api.model('res.partner', 'count', {}, true)
  await api.model('res.partner', 'count', {})
  await api.beginFile('a.png', 5) // quiet, but the person's own doing
  putBack()
  assert.deepEqual(sent, ['1', '1', undefined, undefined])
})

test('a password screen asks for the fewest characters the server says, and before login for the least any company may (F94)', async () => {
  const { leastPasswordLength, FEWEST_EVER } = await import('../src/people/passwords.js')
  const before = session.user
  session.user = null
  assert.equal(leastPasswordLength(), FEWEST_EVER)
  session.user = { settings: { password_minlength: 14 } }
  assert.equal(leastPasswordLength(), 14)
  session.user = { settings: {} }
  assert.equal(leastPasswordLength(), FEWEST_EVER)
  session.user = before
})

test('a page that shows nobody yet names nobody', async () => {
  const putBack = rememberValues(session, 'user')
  session.user = null
  server = () => [200, {}]
  await api.whoami()
  assert.equal(headersSent['Asked-For-User'], undefined)
  putBack()
})

test('a page names the person it shows, and loads again when the server says somebody else logged in since (problem 364)', async () => {
  const putBack = rememberValues(session, 'user')
  let reloads = 0
  globalThis.location = { reload: () => (reloads += 1) }
  session.user = { uid: 7 }
  server = () => refusal(409, 'user_changed')
  await assert.rejects(api.whoami())
  assert.equal(headersSent['Asked-For-User'], '7')
  assert.equal(reloads, 1)
  delete globalThis.location
  putBack()
})
