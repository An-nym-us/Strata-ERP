// Moving a record in a calendar or a Gantt chart, from the press to what the server is sent, and taking it back: the dates
// there were, to the second, and nothing of what somebody else saved meanwhile. The server here keeps its records, does all
// calls of a batch or none, and refuses a change of what is not as the screen showed it, as the real one does.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { createApp } from './drawing.js'
import { loadModule, moduleOf } from './component.js'
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
Object.assign(globalThis, { addEventListener() {}, removeEventListener() {} })

const { useTimes } = await loadModule(new URL('../src/calendar/times.js', import.meta.url), {
  '../search/search.js': moduleOf('export const useSearch = () => globalThis.__search'),
})
const { changeOf, rowChange } = await import('../src/calendar/changes.js')
const { takenBack } = await import('../src/shared/taking-back.js')
const { answer, flashSaved, notify, state } = await import('../src/shared/store.js')
const { api } = await import('../src/server/api.js')
const { setFormats } = await import('../src/server/moments.js')
const { HOUR } = await import('../src/calendar/timeline.js')

const field = (name, type, more = {}) => [name, { name, type, ...more }]
const fields = Object.fromEntries([
  field('name', 'char'), field('begin', 'datetime'), field('end', 'datetime'), field('over', 'boolean'), field('room', 'many2one', { model: 'room' }),
  field('stage', 'char'), field('people', 'many2many', { model: 'person' }), field('waits', 'many2many', { model: 'task' }), field('next', 'many2many', { model: 'task' }),
  field('lines', 'one2many', { model: 'line' }), field('count', 'integer', { readonly: true }),
])
const arch = { name: 'gantt', attrs: { date_start: 'begin', date_stop: 'end', done_field: 'over', dependency_field: 'waits', dependency_inverted_field: 'next' }, children: ['room', 'stage', 'people', 'lines', 'count'].map((name) => ({ name: 'field', attrs: { name }, children: [] })) }

let server // id -> record
let sent // every write as it came
const same = (left, right) => JSON.stringify(left?.id ?? left ?? null) === JSON.stringify(right?.id ?? right ?? null)
// The links a record has after these commands: [4, id] links, [3, id] takes a link away.
const relinked = (links, commands) => commands.reduce((left, [what, one]) => (what === 4 ? [...new Set([...left, one])] : left.filter((other) => other !== one)), links)
const actions = {
  search: ({ domain }) => ({ records: Object.values(server).filter((one) => domain[0]?.[0] !== 'id' || domain[0][2].includes(one.id)) }),
  count: () => ({ count: 0 }),
  write: ({ each }) => {
    sent.push(each)
    each.forEach(({ id, values, was = {} }) => {
      if (Object.keys(was).some((name) => !same(server[id][name], was[name]))) {
        throw Object.assign(new Error('Somebody else saved this record since it was shown here.'), { status: 409 })
      }
      for (const [name, value] of Object.entries(values)) {
        server[id][name] = Array.isArray(value) ? relinked(server[id][name], value) : value
        if (name === 'room') { // the server's own rule: another room, another stage
          server[id].stage = Object.hasOwn(values, 'stage') ? values.stage : `first of ${value}`
          server[id].count += 1
        }
      }
    })
    return { ok: true }
  },
}
// Does calls one after the other, all of them or none; gives their answers as the wire would.
function together(calls) {
  const kept = structuredClone(server)
  const out = []
  for (const [action, body] of calls) {
    try {
      out.push({ result: structuredClone(actions[action](body)) })
    } catch (problem) {
      server = kept
      return calls.map((_, at) => ({ error: at === out.length ? { code: -32001, message: problem.message } : { code: -32002, message: 'not kept' } }))
    }
  }
  return out
}
beforeEach(() => {
  setFormats({ tz: 'America/Chicago' })
  sent = []
  state.message = null
  const task = (id, begin, end, more = {}) => ({ id, name: `task ${id}`, begin, end, over: false, room: null, stage: 'new', people: [5], waits: [], next: [], lines: [], count: 0, ...more })
  server = {
    1: task(1, '2026-12-10 12:00:00', '2026-12-11 12:00:00', { next: [2] }),
    2: task(2, '2026-12-14 12:00:00', '2026-12-15 12:00:00', { waits: [1] }),
  }
  globalThis.fetch = async (path, { body }) => {
    const said = JSON.parse(body)
    const batch = Array.isArray(said)
    const got = together(batch ? said.map((one) => [one.method.split('.').at(-1), one.params]) : [[path.split('/').at(-1), said]])
    const [{ error, result }] = got
    return !batch && error ? { ok: false, status: 409, json: async () => ({ error: { message: error.message } }) } : { ok: true, status: 200, json: async () => (batch ? got.map((one, id) => ({ ...one, id })) : result) }
  }
})

const settled = () => new Promise((resolve) => {
  setTimeout(resolve, 5)
})
// The calendar's or chart's own part, opened on December 2026; `run` gets what useTimes gives.
async function opened(run, busy) {
  globalThis.__search = { view: { scale: 'month', at: '2026-12-01' }, live: { begin() {}, ask: api.model }, domain: () => [], keep() {}, follow() {} }
  let times = null
  const props = { action: { res_model: 'task', context: {}, names: {} }, screens: { fields, may: { write: true, create: true, unlink: true } } }
  const app = createApp({ setup() {
    times = useTimes(props, arch, { first: 0, scales: ['month', 'day'], points: false, grouped: () => ({}) })
    if (busy) {
      times.holdWhile(busy)
    }
    return () => null
  } })
  app.mount({})
  await settled()
  try {
    await run(times, (id) => times.data.events.find((event) => event.id === id))
  } finally {
    app.unmount()
  }
}
const moved = (event, by) => ({ start: event.start + by, stop: event.stop + by, whole: false })
const datesOf = (id) => [server[id].begin, server[id].end]

test('a move is saved with what the screen showed, and Undo puts the dates back', async () => {
  await opened(async (times, event) => {
    await times.move(event(1), moved(event(1), HOUR))
    assert.deepEqual(sent, [[{ id: 1, values: { begin: '2026-12-10 13:00:00', end: '2026-12-11 13:00:00' }, was: { begin: '2026-12-10 12:00:00', end: '2026-12-11 12:00:00', over: false, waits: [] } }]])
    assert.equal(event(1).record.begin, '2026-12-10 13:00:00')
    await answer()
    assert.deepEqual(sent[1], [{ id: 1, values: { begin: '2026-12-10 12:00:00', end: '2026-12-11 12:00:00' }, was: { begin: '2026-12-10 13:00:00', end: '2026-12-11 13:00:00' } }])
    assert.equal(event(1).record.begin, '2026-12-10 12:00:00') // and the screen shows it
  })
})

test('Undo leaves alone what others saved before the move and the screen had not shown', async () => {
  await opened(async (times, event) => {
    const old = event(1)
    Object.assign(server[1], { name: 'as Ben calls it', people: [5, 6] })
    await times.move(old, moved(old, HOUR))
    assert.equal(event(1).record.name, 'as Ben calls it')
    await answer()
    assert.deepEqual([server[1].name, server[1].people, server[1].begin], ['as Ben calls it', [5, 6], '2026-12-10 12:00:00'])
  })
})

test('Undo of several is refused whole where somebody changed one of them since, and what they saved stays', async () => {
  await opened(async (times, event) => {
    const undo = await times.put([1, 2].map((id) => changeOf(times, event(id), moved(event(id), HOUR))))
    server[2].end = '2026-12-20 12:00:00'
    server[1].name = 'renamed' // not of the move: no reason to refuse, and not taken back either
    await assert.rejects(undo, /Somebody else saved/u)
    assert.deepEqual([datesOf(1), datesOf(2)], [['2026-12-10 13:00:00', '2026-12-11 13:00:00'], ['2026-12-14 13:00:00', '2026-12-20 12:00:00']])
    assert.equal(event(2).record.end, '2026-12-20 12:00:00') // the screen shows what is so
  })
})

test('a refused move saves nothing, offers no Undo, says why and shows what is there', async () => {
  await opened(async (times, event) => {
    const [one, two] = [event(1), event(2)]
    server[2].over = true // done meanwhile: it is not moved, and nothing with it
    assert.equal(await times.put([one, two].map((each) => changeOf(times, each, moved(each, HOUR)))), null)
    assert.deepEqual([datesOf(1), datesOf(2)], [['2026-12-10 12:00:00', '2026-12-11 12:00:00'], ['2026-12-14 12:00:00', '2026-12-15 12:00:00']])
    assert.match(state.message.text, /Somebody else saved/u)
    assert.equal(state.message.undo || null, null)
    assert.equal(event(2).record.over, true)
    server[2].over = false
    server[2].waits = [] // its link was taken away meanwhile
    assert.equal(await times.put([changeOf(times, { ...two, record: { ...two.record, over: false } }, moved(two, HOUR))]), null)
  })
})

test('what the server changed with a move goes back with it: to another room and back', async () => {
  await opened(async (times, event) => {
    await times.move(event(1), event(1), { room: 3, people: rowChange(fields.people, 5, 7) })
    assert.deepEqual([server[1].room, server[1].stage, server[1].people], [3, 'first of 3', [7]])
    assert.deepEqual(Object.keys(sent[0][0].values), ['room', 'people']) // the times stay, and are not written
    server[1].people = [7, 8] // one more, put there by somebody else since
    await answer()
    assert.deepEqual([server[1].room, server[1].stage, server[1].people], [null, 'new', [8, 5]])
  })
})

test('the hour that comes twice in autumn: only the end that is pulled is written, and Undo gives the exact dates', async () => {
  Object.assign(server[1], { begin: '2026-11-01 07:30:00', end: '2026-11-02 12:00:00' }) // half past one, the second time
  await opened(async (times, event) => {
    const one = event(1)
    await times.move(one, { start: one.start, stop: one.stop + HOUR, whole: false })
    assert.deepEqual(sent[0][0].values, { end: '2026-11-02 13:00:00' })
    await answer()
    assert.deepEqual(datesOf(1), ['2026-11-01 07:30:00', '2026-11-02 12:00:00'])
    await times.move(event(1), moved(one, 24 * HOUR))
    await answer()
    assert.deepEqual(datesOf(1), ['2026-11-01 07:30:00', '2026-11-02 12:00:00'])
  })
})

test('an end before its start comes back as it was', async () => {
  Object.assign(server[1], { begin: '2026-12-10 12:00:00', end: '2026-12-09 12:00:00' })
  await opened(async (times, event) => {
    await times.move(event(1), moved(event(1), 24 * HOUR))
    assert.deepEqual(datesOf(1), ['2026-12-11 12:00:00', '2026-12-11 12:00:00'])
    await answer()
    assert.deepEqual(datesOf(1), ['2026-12-10 12:00:00', '2026-12-09 12:00:00'])
  })
})

test('a record that a move takes out of sight: only what was written goes back', () => {
  const before = { id: 1, name: 'a', room: { id: 2, name: 'two' }, people: [5] }
  assert.deepEqual(takenBack({ id: 1, values: { room: 3, people: [[3, 5]] } }, before, undefined, fields), { id: 1, values: { room: 2, people: [5] } })
})

test('what is read-only, and lists of a record\'s own parts, are never written back', () => {
  assert.deepEqual(takenBack({ id: 1, values: {} }, { id: 1, count: 1, lines: [1] }, { id: 1, count: 2, lines: [2] }, fields), { id: 1, values: {}, was: {} })
})

test('from row to row: one person takes the place of another, and those without a row are nobody', () => {
  assert.deepEqual(rowChange(fields.people, 5, 7), [[4, 7], [3, 5]])
  assert.deepEqual(rowChange(fields.people, null, 7), [[4, 7]])
  assert.deepEqual(rowChange(fields.people, 5, null), [[3, 5]])
  assert.equal(rowChange(fields.room, 5, 7), 7)
})

test('the clock stands while a bar is held', async (context) => {
  context.mock.timers.enable({ apis: ['setInterval'] })
  let held = true
  await opened(async (times) => {
    times.data.now = 0
    context.mock.timers.tick(20000)
    assert.equal(times.data.now, 0)
    held = false
    context.mock.timers.tick(20000)
    assert.ok(times.data.now > 0)
  }, () => held)
})

test('several calls in one: a refusal of the whole, and one that only fell with another, say the right thing', async () => {
  const wire = (body) => (globalThis.fetch = async () => ({ ok: true, status: 200, json: async () => body }))
  wire({ error: { code: -32600, message: 'a batch needs at least one call' } })
  await assert.rejects(api.together([]), /at least one call/u)
  wire([{ error: { code: -32002, message: 'not kept' } }, { error: { code: -32000, message: 'the reason' } }])
  await assert.rejects(api.together([]), /the reason/u)
  wire([{ result: 1 }, { result: 2 }])
  assert.deepEqual(await api.together([]), [1, 2])
})

test('what was wrong is no longer said once it is saved, and other words stay', () => {
  notify('The address is none')
  flashSaved()
  assert.equal(state.message, null)
  notify('It works', 'ok')
  flashSaved()
  assert.equal(state.message.text, 'It works')
  state.message = null
})
