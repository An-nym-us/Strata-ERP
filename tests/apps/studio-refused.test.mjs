// Tests that a change somebody said no to (apps/studio/editor/src/screens/asking.js) is gone for good: neither undo nor redo brings
// it back, and what was done before and after it stays. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-refused.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, mock, test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { useDraft } = await import('../../apps/studio/editor/src/kit/draft.js')
const { asker } = await import('../../apps/studio/editor/src/screens/asking.js')
const { asHomes, asWritten } = await import('../../apps/studio/editor/src/screens/homes.js')
const { parseXml } = await import('../../client/src/views/xml.js')

const field = (name) => ({ tag: 'field', name, nth: 1 })
const [NAME, EMAIL] = [field('name'), field('email')]
const hide = (what) => (changes) => [...changes, { do: 'set', what, attribute: 'invisible', value: '1' }]
const call = (what, value) => (changes) => [...changes.filter((one) => one.what.name !== what.name || one.attribute !== 'string'), { do: 'set', what, attribute: 'string', value }]
const settle = () => new Promise((done) => {
  setImmediate(done)
})

// A form where nothing can be saved without what is `needed`. `screen.takeAway(wish, home)` changes it and asks, as side.js does.
function openForm(needed = ['name']) {
  const shipped = parseXml('<form><field name="name"/><field name="email"/></form>')
  const draft = useDraft('studio.screen')
  Object.assign(draft, { thing: 1, content: [], published: { number: 1, content: [] }, ready: true })
  const screen = {
    shipped,
    draft,
    kind: 'form',
    address: '47',
    fields: {},
    fieldsAt: () => ({}),
    pictures: {},
    pending: false,
    settled: async () => true,
    nodeOf: () => null,
    nameAt: (home) => home.name,
    nameNow: (home) => home.name,
    wanted: () => asHomes(shipped, draft.content),
    change: (wish) => draft.change(asWritten(shipped, wish(screen.wanted()))),
  }
  const isHidden = (changes, name) => changes.some((one) => one.attribute === 'invisible' && one.what.name === name)
  const need = (name) => ({ why: 'required', field: name, label: '', app: 'contacts', roles: [], stops: true })
  const { askNeeds } = asker(screen, async (changes) => {
    await screen.answers
    return needed.filter((name) => isHidden(changes, name)).map(need)
  })
  screen.takeAway = (wish, home) => {
    const before = screen.wanted()
    screen.change(wish)
    askNeeds([before, screen.wanted()], home, 'invisible', Promise.resolve(true))
    return settle()
  }
  const refuse = () => {
    screen.question.reply('keep')
    return settle()
  }
  return { draft, screen, refuse }
}
// What is said of the elements, in short.
const told = (changes) => changes.map((one) => `${one.what.name} ${one.attribute} ${one.value}`)
const steps = ({ done, content, undone }) => [done, [content], undone].map((contents) => contents.map(told))

beforeEach(() => {
  mock.timers.reset()
  mock.timers.enable({ apis: ['setTimeout'] }) // nothing is sent: there is no server
})

test('a change that was refused is not there to be done again', async () => {
  const { draft, screen, refuse } = openForm()
  await screen.takeAway(hide(NAME), NAME)
  assert.ok(screen.question)
  await refuse()
  assert.deepEqual(steps(draft), [[], [[]], []])
  draft.redo()
  assert.deepEqual([draft.content, draft.changed], [[], false])
})

test('what was done before a refused change can still be undone, and is not changed by it', async () => {
  const { draft, screen, refuse } = openForm()
  screen.change(call(NAME, 'Client'))
  await screen.takeAway(hide(NAME), NAME)
  await refuse()
  assert.deepEqual(steps(draft), [[[]], [['name string Client']], []])
})

test('what was done or undone after a refused change stays, without it', async () => {
  const { draft, screen, refuse } = openForm()
  await screen.takeAway(hide(NAME), NAME)
  screen.change(hide(EMAIL))
  screen.change(call(EMAIL, 'Post'))
  draft.undo()
  await refuse()
  const [hidden, both] = [['email invisible 1'], ['email invisible 1', 'email string Post']]
  assert.deepEqual(steps(draft), [[[]], [hidden], [both]])
  draft.redo()
  assert.deepEqual(told(draft.content), both)
  draft.undo()
  draft.undo()
  assert.deepEqual(draft.content, [])
})

test('of two changes that were made before the first question came, neither comes back once both were refused', async () => {
  const { draft, screen, refuse } = openForm(['name', 'email'])
  let answer = null
  screen.answers = new Promise((done) => {
    answer = done
  })
  screen.change(call(NAME, 'Client'))
  await screen.takeAway(hide(NAME), NAME)
  await screen.takeAway(hide(EMAIL), EMAIL)
  screen.change(call(EMAIL, 'Post'))
  assert.ok(!screen.question)
  answer()
  await settle()
  await refuse()
  const [named, both] = [['name string Client'], ['email invisible 1', 'name string Client']]
  assert.deepEqual(steps(draft), [[[], named, both], [['email invisible 1', 'email string Post', 'name string Client']], []])
  assert.ok(screen.question, 'the second is asked about as well')
  await refuse()
  assert.deepEqual(steps(draft), [[[]], [named], []])
})

test('two refusals of the same thing are one question', async () => {
  const { draft, screen, refuse } = openForm()
  let answer = null
  screen.answers = new Promise((done) => {
    answer = done
  })
  await screen.takeAway(hide(NAME), NAME)
  await screen.takeAway(hide(NAME), NAME)
  answer()
  await settle()
  await refuse()
  assert.deepEqual([screen.question, steps(draft)], [null, [[], [[]], []]])
})

test('a refused change is taken back only once what is on its way with it has arrived, and on no other screen', async () => {
  const { draft, screen, refuse } = openForm()
  await screen.takeAway(hide(NAME), NAME)
  let arrive = null
  Object.assign(screen, { pending: true, settled: () => new Promise((done) => {
    arrive = done
  }) })
  await refuse()
  assert.deepEqual(told(draft.content), ['name invisible 1'])
  screen.change(hide(EMAIL))
  screen.pending = false
  arrive()
  await settle()
  assert.deepEqual(steps(draft), [[[]], [['email invisible 1']], []])
  await screen.takeAway(hide(NAME), NAME)
  screen.pending = true
  await refuse()
  Object.assign(screen, { address: '', pending: false })
  arrive()
  await settle()
  assert.deepEqual(told(draft.content), ['email invisible 1', 'name invisible 1'])
})
