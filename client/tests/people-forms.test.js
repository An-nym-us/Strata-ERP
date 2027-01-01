// The small forms people log in with and look after their access with: what each asks the server, what a refusal leaves on the
// screen, and what is taken in when the answer comes.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { reactive } from 'vue'

import { opened } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
Object.assign(globalThis, { addEventListener() {}, removeEventListener() {}, location: { origin: 'https://strata.test', pathname: '/' } })

const { api, session } = await import('../src/server/api.js')
const partAt = async (file) => (await import(`../src/${file}`)).default
const parts = {
  account: await partAt('people/AccountScreen.vue'),
  agents: await partAt('agents/AgentList.vue'),
  login: await partAt('people/LoginScreen.vue'),
  passkeys: await partAt('people/PasskeyList.vue'),
  password: await partAt('people/PasswordScreen.vue'),
  setUp: await partAt('people/TwoFactorSetUp.vue'),
  twoFactor: await partAt('people/TwoFactor.vue'),
  user: await partAt('people/UserAccess.vue'),
}

// The pretended server: `answers` by the name of the question, a value or what makes one; every question is kept in `asked`.
let asked = []
let answers = {}
const refusal = (code) => () => Promise.reject(Object.assign(new Error(`refused: ${code}`), { code }))
const askedFor = (name) => async (...args) => {
  asked.push([name, ...args])
  const answer = answers[name]
  return typeof answer === 'function' ? answer(...args) : (answer ?? {})
}
Object.keys(api).filter((name) => typeof api[name] === 'function').forEach((name) => {
  api[name] = askedFor(name)
})
const questions = (name) => asked.filter(([one]) => one === name).map(([, ...args]) => args)
beforeEach(() => {
  asked = []
  answers = {}
  session.user = { uid: 1, login: 'ada', name: 'Ada' }
})

test('a login that is refused says why, and the password is typed again; the code asked for next is no refusal', async () => {
  const { got } = opened(parts.login)
  got.login.value = 'ada'
  got.password.value = 'typed'
  answers.login = refusal('wrong_password')
  await got.submit()
  assert.deepEqual([got.problem.value, got.password.value, got.busy.value], ['That password is wrong.', '', false])
  got.password.value = 'typed'
  answers.login = refusal('code_required')
  await got.submit()
  assert.deepEqual([got.problem.value, got.second.value, got.password.value, got.busy.value], ['', true, 'typed', false])
  assert.deepEqual(questions('login').at(-1), ['ada', 'typed', {}])
})

test('a wrong code leaves the password there and clears the code; a wrong backup code is called one', async () => {
  const { got } = opened(parts.login)
  got.second.value = true
  const typed = async (code, refused) => {
    got.password.value = 'typed'
    got.code.value = code
    answers.login = refusal(refused)
    await got.submit()
    return [got.problem.value, got.code.value, got.password.value, got.second.value]
  }
  const [wrong, ...left] = await typed('123456', 'wrong_code')
  assert.match(wrong, /^That code is not right/u)
  assert.deepEqual(left, ['', 'typed', true])
  assert.deepEqual(questions('login')[0][2], { code: '123456', trust: false })
  got.swap()
  assert.deepEqual(await typed('backup', 'wrong_code'), ['That backup code is wrong, or it was used already.', '', 'typed', true])
  assert.equal(got.backup.value, true)
  await typed('backup', 'wrong_password') // the password was changed meanwhile: from the beginning
  assert.deepEqual([got.second.value, got.backup.value, got.password.value], [false, false, ''])
})

test('while the server cannot be reached the login stays where it is, with what was typed, and only the button tries again', async () => {
  const { got } = opened(parts.login)
  const unreached = (code) => () => Promise.reject(Object.assign(new Error('of the server'), { code, unanswered: true }))
  const pressed = async (answer) => {
    answers.login = answer
    await got.submit()
    return [got.login.value, got.password.value, got.code.value, got.trust.value, got.second.value, got.backup.value, got.busy.value]
  }
  Object.assign(got.login, { value: 'ada' })
  Object.assign(got.password, { value: 'typed' })
  assert.deepEqual(await pressed(unreached('')), ['ada', 'typed', '', false, false, false, false])
  assert.match(got.problem.value, /^The server cannot be reached at the moment\./u)
  assert.equal(questions('login').length, 1)
  await pressed(refusal('code_required'))
  got.swap()
  got.code.value = 'backup'
  got.trust.value = true
  const typed = ['ada', 'typed', 'backup', true, true, true, false]
  assert.deepEqual(await pressed(unreached('')), typed)
  assert.match(got.problem.value, /^The server cannot be reached at the moment\./u)
  assert.equal(questions('login').length, 3, 'nothing is sent again by itself')
  assert.deepEqual(await pressed(unreached('busy')), typed)
  assert.match(got.problem.value, /^Too many attempts are waiting\./u)
  assert.deepEqual(await pressed({}), typed)
  assert.equal(got.problem.value, '')
  assert.deepEqual(questions('login').slice(2), Array(3).fill(['ada', 'typed', { code: 'backup', trust: true }]))
})

test('a link for who forgot the password is said to be sent only when it was', async () => {
  const { got } = opened(parts.login)
  got.login.value = 'ada'
  answers.askForgotLink = refusal('busy')
  await got.askLink()
  assert.equal(got.asked.value, false)
  assert.notEqual(got.problem.value, '')
  answers.askForgotLink = {}
  await got.askLink()
  assert.deepEqual([got.asked.value, got.problem.value, questions('askForgotLink')], [true, '', [['ada'], ['ada']]])
})

test('a new password that was typed two ways is not sent, and a refused one can be tried again', async () => {
  const { got } = opened(parts.password)
  got.fresh.value = 'one'
  got.again.value = 'two'
  await got.submit()
  assert.deepEqual([questions('changePassword').length, got.busy.value], [0, false])
  got.again.value = 'one'
  answers.changePassword = refusal('wrong_password')
  await got.submit()
  assert.deepEqual([questions('changePassword'), got.problem.value, got.busy.value], [[['', 'one']], 'That password is wrong.', false])
})

test('a key that was made is shown and the form is empty; refused, what was typed stays', async () => {
  const { got } = opened(parts.account)
  const { data } = got
  await got.make()
  assert.deepEqual([questions('makeKey').length, data.problem], [0, 'Give the key a name first.'])
  Object.assign(data, { name: ' script ', password: 'mine' })
  answers.makeKey = refusal('wrong_password')
  await got.make()
  assert.deepEqual([data.problem, data.name, data.password, data.made], ['That password is wrong.', ' script ', 'mine', ''])
  answers = { makeKey: { id: 7, key: 'shown once' }, keys: [{ id: 7 }] }
  await got.make()
  assert.deepEqual([data.made, data.madeId, data.name, data.until, data.password, data.keys.length, data.busy], ['shown once', 7, '', '', '', 1, false])
  assert.deepEqual(questions('makeKey').at(-1), ['script', 'mine', ''])
})

test('an agent that was made shows its key once, also after the list is read again', async () => {
  answers = { agents: { agents: [], apps: [] }, makeAgent: { id: 3, key: 'agent key' } }
  const { got } = opened(parts.agents)
  const { data } = got
  got.start('new')
  await got.submit()
  assert.deepEqual([questions('makeAgent').length, data.problem], [0, 'Tick what it may look at first.'])
  data.lines = [{ app: 'sale', look: true, change: false, delete: false }]
  Object.assign(data, { name: 'helper', password: 'mine' })
  answers.makeAgent = refusal('wrong_password')
  await got.submit()
  assert.deepEqual([data.problem, data.asking, data.password], ['That password is wrong.', 'new', 'mine'])
  answers.makeAgent = { id: 3, key: 'agent key' }
  await got.submit()
  assert.deepEqual([data.made, data.madeId, data.asking, data.password, data.problem, data.busy], ['agent key', 3, null, '', '', false])
})

test('a passkey is taken away with the password; refused, the question stays open', async () => {
  answers = { passkeys: [{ id: 5 }] }
  const { got } = opened(parts.passkeys)
  const { data } = got
  got.start({ id: 5 })
  data.password = 'mine'
  answers.removePasskey = refusal('wrong_password')
  await got.submit()
  assert.deepEqual([data.problem, data.asking.id, data.busy], ['That password is wrong.', 5, false])
  answers = { passkeys: [] }
  await got.submit()
  assert.deepEqual([questions('removePasskey').at(-1), data.keys, data.asking, data.password], [[5, 'mine'], [], null, ''])
})

test('new backup codes stay on the screen when the state is read again, and switching off shows none', async () => {
  answers = { twoFactor: { on: true }, newCodes: { codes: ['a', 'b'] } }
  const { got } = opened(parts.twoFactor, { user: 0 })
  const { data } = got
  got.start('codes')
  data.password = 'mine'
  await got.submit()
  assert.deepEqual([data.codes, data.asking, data.password, questions('newCodes')], [['a', 'b'], '', '', [['mine']]])
  got.start('off')
  await got.submit()
  assert.deepEqual([data.codes, questions('endTwoFactor')], [[], [['', 0]]])
})

test('the code of the phone is cleared whatever the answer was, and a set-up that took too long begins again', async () => {
  const { got } = opened(parts.setUp)
  const { data } = got
  data.password = 'mine'
  answers = { beginTwoFactor: { secret: 'ABCDEFGH' } }
  await got.begin()
  assert.deepEqual([data.secret, data.password, got.inFours.value], ['ABCDEFGH', '', 'ABCD EFGH'])
  const confirmed = async (answer) => {
    data.code = '123456'
    answers.confirmTwoFactor = answer
    await got.confirm()
    return [data.code, data.secret, data.codes, Boolean(data.problem), data.busy]
  }
  assert.deepEqual(await confirmed(refusal('wrong_code')), ['', 'ABCDEFGH', [], true, false])
  assert.deepEqual(await confirmed({ codes: ['a'] }), ['', 'ABCDEFGH', ['a'], false, false])
  assert.deepEqual(await confirmed(refusal('begin_again')), ['', '', ['a'], true, false])
})

// ---- what somebody who manages users does for another ------------------------------------------------------------

const formOf = (values = {}) => reactive({ id: 9, values, refreshed: 0, refresh() {
  this.refreshed += 1
} })

test('a made-up password, a link shown and a link mailed are each called what they are, whatever is chosen next', async () => {
  const { got } = opened(parts.user, {}, { form: formOf() })
  const { give } = got
  const given = async (how, answer) => {
    Object.assign(give, { how, own: 'mine' }, answer)
    const done = got.submit()
    give.how = 'typed' // chosen while the answer is on its way
    await done
    return [give.made, give.isLink, give.sent, give.done, give.own, give.problem, give.busy]
  }
  answers = { givePassword: { password: 'made up' }, makePasswordLink: { key: 'k1' } }
  assert.deepEqual(await given('made'), ['made up', false, '', true, '', '', false])
  assert.deepEqual(await given('link'), ['https://strata.test/#/password/k1', true, '', true, '', '', false])
  answers.makePasswordLink = { sent: 'ada@strata.test' }
  assert.deepEqual(await given('link'), ['', true, 'ada@strata.test', true, '', '', false])
  answers.givePassword = refusal('wrong_password')
  assert.deepEqual(await given('made'), ['', true, '', false, 'mine', 'That password is wrong.', false])
  assert.deepEqual(questions('givePassword').at(-1), [9, 'mine', null])
  Object.assign(give, { how: 'typed', fresh: 'short' })
  await got.submit()
  assert.match(give.problem, /characters or more/u)
  assert.equal(questions('givePassword').length, 2)
})

test('an address is confirmed as it was shown, and the password is typed again after a refusal', async () => {
  const form = formOf({ email: 'new@strata.test' })
  const { got } = opened(parts.user, {}, { form })
  got.address.own = 'mine'
  answers.confirmAddress = refusal('wrong_password')
  await got.confirmAddress()
  assert.deepEqual([got.address.own, got.address.problem, got.address.busy, form.refreshed], ['', 'That password is wrong.', false, 0])
  got.address.own = 'mine'
  answers.confirmAddress = {}
  await got.confirmAddress()
  assert.deepEqual([questions('confirmAddress').at(-1), got.address.own, got.address.problem, form.refreshed], [[9, 'new@strata.test', 'mine'], '', '', 1])
})
