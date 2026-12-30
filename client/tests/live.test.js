// Screens that follow what others save: what is asked, what is drawn at once and what waits; and that no view asks another way.
import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { test } from 'node:test'
import { doTimes, rememberValues } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { api, session } = await import('../src/server/api.js')
const { keepFollowing, lookOnce, newsOf, useLive } = await import('../src/server/live.js')
const listeners = {}
const listen = (name, run) => (listeners[name] = run)
globalThis.window = { addEventListener: listen, removeEventListener: () => {} }
globalThis.document = { visibilityState: 'visible', addEventListener: listen, removeEventListener: () => {} }

// A server that holds rows; `asked` are the questions asked one by one, `news` what the next look answers, by the model's name.
function serve(rows) {
  const server = { rows, asked: [], looks: [], news: {}, others: [] }
  api.model = async (model, action, body) => {
    server.asked.push(`${model}/${action}`)
    return { records: server.rows.map((row) => ({ ...row })), ...(body.live ? { live: `note ${server.asked.length}` } : {}) }
  }
  api.live = async (body) => {
    server.looks.push(body)
    return { wait: 1500, others: server.others, answers: body.questions.map(({ model, basis }) => ({ basis: `${basis}+`, ...(server.news[model] || {}) })) }
  }
  return server
}

test('news: which records read differently, which are new, and whether the rows are others', () => {
  const one = { id: 1, name: 'a' }
  const two = { id: 2, name: 'b' }
  assert.deepEqual(newsOf({ records: [one, two] }, { records: [one, { ...two, name: 'c' }] }), { fresh: [], changed: [2], moved: false })
  assert.deepEqual(newsOf({ records: [one] }, { records: [two, one] }), { fresh: [2], changed: [], moved: true })
  assert.deepEqual(newsOf({ records: [one, two] }, { records: [two, one] }), { fresh: [], changed: [], moved: true })
  assert.deepEqual(newsOf({ count: 1 }, { count: 2 }), { fresh: [], changed: [], moved: false })
  assert.deepEqual(newsOf({ records: [one] }, null), { fresh: [], changed: [], moved: true })
})

test('a screen nobody uses reads itself again from the answer, without asking for it', async () => {
  const server = serve([{ id: 1, name: 'a' }])
  let shown
  const live = useLive()
  live.follow(async () => {
    live.begin()
    shown = (await live.ask('m', 'search', { domain: [] })).records
  })
  assert.equal(await lookOnce(), 1000) // nothing is on screen: the server is not asked
  assert.equal(server.looks.length, 0)
  shown = (await live.ask('m', 'search', { domain: [] })).records
  shown[0].name = 'typed over' // what a screen does with its copy is its own business
  assert.equal(await lookOnce(), 1500)
  assert.equal(shown[0].name, 'typed over')
  server.news = { m: { answer: { records: [{ id: 2, name: 'new' }, { id: 1, name: 'a' }] } } }
  await lookOnce()
  assert.deepEqual(shown.map((one) => one.name), ['new', 'a'])
  assert.equal(server.asked.length, 1)
  assert.deepEqual([...live.state.lit], [2])
  assert.equal(live.state.waiting, null)
  server.news = {}
  await lookOnce()
  assert.equal(server.looks.at(-1).questions[0].basis, 'note 1++') // each look goes on from the one before
  live.stop()
})

test('a screen read again twice at once says nothing of it, also when the first is through', async () => {
  const loud = []
  api.model = async (_model, _action, _body, quiet) => {
    loud.push(!quiet)
    return { records: [], live: 'note' }
  }
  const ends = []
  const live = useLive()
  live.follow(async () => {
    live.begin()
    await new Promise((end) => {
      ends.push(end)
    })
    await live.ask('m', 'search', { domain: [ends.length] })
  })
  const both = [live.show(), live.show()]
  ends[0]()
  await both[0]
  ends[1]()
  await both[1]
  assert.deepEqual(loud, [false, false])
  await live.ask('m', 'search', { domain: ['by the person'] })
  assert.deepEqual(loud, [false, false, true])
  live.stop()
})

test('while a screen is used, what changed changes in place and what is new waits', async () => {
  const server = serve([{ id: 1, name: 'a' }, { id: 2, name: 'b' }])
  let held = []
  let busy = false
  const reads = []
  const live = useLive()
  live.follow(async (quiet) => {
    reads.push(quiet)
    live.begin()
    held = (await live.ask('m', 'search', {})).records
  }, { records: () => held, busy: () => busy })
  held = (await live.ask('m', 'search', {})).records
  busy = true
  server.news = { m: { answer: { records: [{ id: 3, name: 'c' }, { id: 1, name: 'a' }, { id: 2, name: 'other' }] } } }
  await lookOnce()
  assert.deepEqual(held.map((one) => one.name), ['a', 'other'])
  assert.deepEqual([...live.state.lit], [2])
  assert.equal(live.state.waiting, 1)
  assert.deepEqual(reads, [])
  server.news = {}
  await lookOnce()
  assert.equal(live.state.waiting, 1) // still in use
  busy = false
  await lookOnce() // put down: it comes by itself
  assert.deepEqual(held.map((one) => one.name), ['c', 'a', 'other'])
  assert.deepEqual(reads, [true])
  assert.equal(live.state.waiting, null)
  assert.equal(server.asked.length, 1)

  const following = keepFollowing()
  following.start()
  listeners.pointermove() // the mouse moves over the screen
  following.stop()
  server.news = { m: { answer: { records: [{ id: 1, name: 'a' }] } } }
  await lookOnce()
  assert.equal(live.state.waiting, 0) // nothing new, but others went
  await live.show()
  assert.deepEqual(held.map((one) => one.id), [1])
  // Still in use, with something new waiting: a change that moves nothing changes in place and the new one goes on waiting (324).
  server.news = { m: { answer: { records: [{ id: 4, name: 'd' }, { id: 1, name: 'a' }] } } }
  await lookOnce()
  assert.equal(live.state.waiting, 1)
  server.news = { m: { answer: { records: [{ id: 4, name: 'd' }, { id: 1, name: 'renamed' }] } } }
  await lookOnce()
  assert.equal(live.state.waiting, 1)
  assert.deepEqual(held.map((one) => one.name), ['renamed'])
  live.stop()
})

test('what the person changed themselves is never offered to them: it shows at once, or when they are done typing', async () => {
  const server = serve([{ id: 1, name: 'a' }, { id: 2, name: 'b' }])
  let held = []
  let busy = false
  const live = useLive()
  live.follow(async () => {
    live.begin()
    held = (await live.ask('m', 'search', {})).records
  }, { records: () => held, busy: () => busy })
  held = (await live.ask('m', 'search', {})).records
  const following = keepFollowing()
  following.start()
  listeners.pointermove() // the screen is in use
  following.stop()
  const says = async (mine, ...records) => {
    server.news = { m: { mine, answer: { records } } }
    await lookOnce()
    server.news = {}
  }
  await says(true, { id: 3, name: 'own' }, { id: 1, name: 'a' }, { id: 2, name: 'b' })
  assert.deepEqual([held.map((one) => one.id), live.state.waiting], [[3, 1, 2], null])
  busy = true // typing in the next row
  await says(true, { id: 4, name: 'own too' }, { id: 3, name: 'own' }, { id: 1, name: 'a' }, { id: 2, name: 'renamed' })
  assert.deepEqual([held.map((one) => one.name), live.state.waiting], [['own', 'a', 'renamed'], null])
  await lookOnce()
  assert.equal(held.length, 3) // still typing
  busy = false
  await lookOnce()
  assert.deepEqual([held.map((one) => one.id), live.state.waiting], [[4, 3, 1, 2], null])
  // What others changed in place is there to be seen already: nothing to offer either.
  busy = true
  await says(false, { id: 4, name: 'of another' }, { id: 3, name: 'own' }, { id: 1, name: 'a' }, { id: 2, name: 'renamed' })
  assert.deepEqual([held[0].name, live.state.waiting], ['of another', null])
  await says(false, { id: 5, name: 'new' }, { id: 4, name: 'of another' })
  assert.equal(live.state.waiting, 1)
  await says(true, { id: 6, name: 'own' }, { id: 5, name: 'new' }, { id: 4, name: 'of another' })
  assert.equal(live.state.waiting, 1) // one of others: the person's own is not counted
  live.stop()
})

test('a form is told and decides itself; its own saving is not news; who else is there is shown', async () => {
  const server = serve([{ id: 1, name: 'a' }])
  const told = []
  let busy = false
  const live = useLive()
  live.follow(() => assert.fail('a form is not read again by itself'), { open: () => ({ model: 'm', id: 1 }), skip: () => busy, news: (answers) => told.push(answers.map(({ before, answer }) => [before.records[0].name, answer && answer.records[0].name])) })
  await live.ask('m', 'read', { ids: [1] })
  server.others = [{ id: 5, name: 'Eva' }]
  server.news = { m: { answer: { records: [{ id: 1, name: 'b' }] } } }
  busy = true
  await lookOnce()
  assert.deepEqual(server.looks.at(-1).questions, [])
  assert.deepEqual(told, [])
  busy = false
  await lookOnce()
  assert.deepEqual(server.looks.at(-1).open, { model: 'm', id: 1 })
  assert.deepEqual(told, [[['a', 'b']]])
  assert.deepEqual(live.state.others, [{ id: 5, name: 'Eva' }])
  server.news = { m: { gone: true } }
  await lookOnce()
  assert.deepEqual(told.at(-1), [['b', null]])
  await lookOnce()
  assert.deepEqual(server.looks.at(-1).questions, []) // what is gone is not asked about again
  live.stop()
})

test('more questions than fit are asked in turns, and nothing is asked once it is switched off', async () => {
  const server = serve([{ id: 1 }])
  const live = useLive()
  live.follow(() => {})
  await doTimes(70, (at) => live.ask('m', 'read', { ids: [at] }))
  const asked = async () => {
    await lookOnce()
    return server.looks.at(-1).questions.length
  }
  assert.deepEqual([await asked(), await asked(), await asked()], [60, 10, 60])
  const putBack = rememberValues(api, 'live')
  api.live = async () => ({ later: true, wait: 700 })
  assert.equal(await lookOnce(), 700)
  putBack()
  assert.equal(await asked(), 10)
  api.live = async () => ({ off: true })
  assert.equal(await lookOnce(), null)
  live.stop()
  session.user = null
})

test('a screen that asks for what is followed and never said how it is read again is told so', async () => {
  const live = useLive()
  await assert.rejects(live.show(), /never said how it reads itself again/u)
  const server = serve([])
  await assert.rejects(live.ask('m', 'search', { domain: [] }), /never said how it reads itself again/u)
  assert.deepEqual(server.asked, [])
  live.follow(() => {})
  assert.deepEqual(await live.ask('m', 'search', { domain: [] }), { records: [] })
  live.stop()
})

// Every question whose answer stays on a screen goes through useLive's `ask`. One that is asked once says why, in a comment
// "asked once: ..." on its line or the one above.
test('no view asks for records in a way that does not follow what others save', () => {
  const folder = join(import.meta.dirname, '..', 'src')
  const wrong = []
  for (const name of readdirSync(folder, { recursive: true }).filter((one) => /\.(js|vue)$/u.test(one) && !/^server[\\/](live|api)\.js$/u.test(one))) {
    const lines = readFileSync(join(folder, name), 'utf8').split('\n')
    lines.forEach((line, at) => {
      if (/api\.model\([^)]*'(search|search_read|read|count|read_group)'/u.test(line) && !/asked once: \S/u.test(line) && !/asked once: \S/u.test(lines[at - 1] || '')) {
        wrong.push(`${name}:${at + 1}`)
      }
    })
  }
  assert.deepEqual(wrong, [])
})
