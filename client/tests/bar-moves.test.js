// Moving a bar of a Gantt chart, by the pointer and by the keys: what is shown while it moves, what is saved in one go when
// it is let go, and what happens with the switch "Move what waits along" off.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { computed, reactive } from 'vue'
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
Object.assign(globalThis, { window: new EventTarget(), document: { documentElement: { classList: { add() {}, remove() {} } } }, requestAnimationFrame: () => 0, cancelAnimationFrame: () => {} })

const { useBarMoves } = await import('../src/calendar/bar-moves.js')
const { session } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')
const { DAY, timesOf } = await import('../src/calendar/timeline.js')

const PARTS = { start: 'begin', stop: 'end', before: 'waits', after: 'next', done: 'over', type: 'date' }
const fields = { name: { type: 'char' }, begin: { type: 'date' }, end: { type: 'date' }, room: { type: 'char' }, over: { type: 'boolean' }, waits: { type: 'many2many' } }
const day = (at) => `2026-03-${String(at).padStart(2, '0')}`
const record = (id, begin, end, waits = [], next = [], over = false) => ({ id, name: `task ${id}`, begin: day(begin), end: day(end), waits, next, over })

let asked = [] // what the server was asked
let server = {} // the records it knows besides those on screen
beforeEach(() => {
  asked = []
  server = {}
  session.user = { uid: 1, settings: { gantt_moves_waiting: true } }
  state.toasts?.splice(0)
  globalThis.fetch = async (path, { body }) => {
    const said = JSON.parse(body)
    asked.push([path, said])
    const ids = path.endsWith('/search') ? said.domain[0][2] : []
    return { ok: true, status: 200, json: async () => ({ records: ids.map((id) => server[id]).filter(Boolean) }) }
  }
})

// A chart of a month, a day 10 pixels wide, with these records on screen; `more`: what its view says besides.
function chart(records, { refuse = false, more = {} } = {}) {
  const parts = { ...PARTS, ...more }
  const data = reactive({ events: records.map((one) => ({ id: one.id, record: one, ...timesOf(one, parts) })), open: null })
  const puts = []
  const times = {
    data, fields, parts, movable: true, model: 'task',
    names: computed(() => ['name', 'begin', 'end', 'waits', 'next', 'over']),
    scale: computed(() => 'month'),
    put: async (changes) => {
      puts.push(changes)
      return refuse ? null : async () => puts.push('back')
    },
  }
  times.move = async (event, to, values, after) => {
    puts.push([{ id: event.id, alone: true }])
    await after(async () => puts.push('back'), () => {})
  }
  const rows = [{ key: 'a' }, { key: 'b' }]
  const moves = useBarMoves(times, { faceAt: (x) => x * (DAY / 10), rowAt: (y) => rows[Math.floor(y / 100)] || null, rowValues: (from, to) => (to && from.key !== to.key ? { room: to.key } : {}), scroller: () => ({ getBoundingClientRect: () => ({ left: 0, right: 1000, top: 0, bottom: 1000 }), scrollLeft: 0, scrollTop: 0 }) })
  const event = (id) => data.events.find((one) => one.id === id)
  return { moves, puts, rows, data, event, bar: (id) => ({ event: event(id), key: `a/${id}` }) }
}
const settled = () => new Promise((resolve) => {
  setTimeout(resolve, 20)
})
const pointer = (type, x, y) => globalThis.window.dispatchEvent(Object.assign(new Event(type, { cancelable: true }), { clientX: x, clientY: y }))
const press = (x, y) => ({ button: 0, pointerType: 'mouse', clientX: x, clientY: y })
const saved = (changes) => Object.fromEntries(changes.map(({ id, values }) => [id, [values.begin, values.end]]))

test('a drag: what waits slides along while the bar moves, and all of it is saved at once', async () => {
  const { moves, puts, rows, bar, event } = chart([record(1, 2, 3, [], [2]), record(2, 6, 8, [1], [3]), record(3, 9, 9, [2]), record(4, 5, 5)])
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 120, 50)
  assert.deepEqual([...moves.moving.keys()], [1, 2, 3])
  assert.equal(moves.moving.get(2).start, event(2).start + (2 * DAY))
  assert.match(moves.drag.text, /2 move along/u)
  assert.equal(moves.busy(), true)
  pointer('pointermove', 90, 50)
  assert.equal(moves.moving.get(3).start, event(3).start - DAY)
  assert.equal(puts.length, 0) // nothing is saved on the way
  pointer('pointerup', 90, 50)
  await settled()
  assert.equal(puts.length, 1)
  assert.deepEqual(saved(puts[0]), { 1: [day(1), day(2)], 2: [day(5), day(7)], 3: [day(8), day(8)] })
  // For the server to see whether somebody moved it since, or it is done by now, or waits for something else.
  assert.deepEqual(puts[0][1].was, { begin: day(6), end: day(8), over: false, waits: [1] })
  assert.equal(moves.moving.size, 0)
  assert.equal(moves.busy(), false)
})

test('a drag: what waits but is not on screen is read and moves too', async () => {
  server = { 2: record(2, 26, 28, [1]) }
  const { moves, puts, rows, bar } = chart([record(1, 2, 3, [], [2])])
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 110, 50)
  pointer('pointerup', 110, 50) // let go before the answer came
  await settled()
  assert.deepEqual(asked.map(([path, body]) => [path, body.domain]), [['/api/models/task/search', [['id', 'in', [2]]]]])
  assert.deepEqual(saved(puts[0]), { 1: [day(3), day(4)], 2: [day(27), day(29)] })
})

test('a drag: when what waits cannot be read nothing is moved', async () => {
  const { moves, puts, rows, bar } = chart([record(1, 2, 3, [], [2])])
  globalThis.fetch = async () => ({ ok: false, status: 500, json: async () => ({}) })
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 130, 50)
  pointer('pointerup', 130, 50)
  await settled()
  assert.equal(puts.length, 0)
  assert.equal(moves.busy(), false)
})

test('a drag: never before what it waits for ends, and no further is said', () => {
  const { moves, rows, bar, event } = chart([record(1, 2, 3, [], [2]), record(2, 6, 8, [1])])
  moves.pick(press(100, 50), bar(2), rows[0])
  pointer('pointermove', 20, 50)
  assert.equal(moves.moving.get(2).start, event(1).stop)
  assert.equal(moves.moving.get(2).stop - moves.moving.get(2).start, 3 * DAY)
  assert.match(moves.drag.text, /not before what it waits for ends/u)
  globalThis.window.dispatchEvent(Object.assign(new Event('keydown'), { key: 'Escape' }))
  assert.equal(moves.moving.size, 0)
})

test('an end that is pulled takes along what waits; a start does not; neither goes past the other end', async () => {
  const { moves, puts, rows, bar, event } = chart([record(1, 4, 5, [], [2]), record(2, 6, 8, [1])])
  moves.pick(press(100, 50), bar(1), rows[0], 'end')
  pointer('pointermove', 120, 150) // the row under the pointer does not count for an end
  assert.equal(moves.moving.get(2).start, event(2).start + (2 * DAY))
  assert.equal(moves.drag.row.key, 'a')
  pointer('pointermove', 10, 50)
  assert.equal(moves.moving.get(1).stop, event(1).start + DAY)
  pointer('pointerup', 120, 50)
  await settled()
  assert.deepEqual(Object.keys(saved(puts[0])), ['1', '2'])
  assert.deepEqual(puts[0][0].values, { end: day(4) }) // its start stays, and is not written
  moves.pick(press(100, 50), bar(1), rows[0], 'start')
  pointer('pointermove', 200, 50)
  assert.equal(moves.moving.get(1).start, event(1).stop - DAY)
  assert.equal(moves.moving.has(2), false)
  pointer('pointercancel', 0, 0)
})

test('a bar shorter than one step is made no longer by pulling an end inwards, or hardly at all', () => {
  const short = { ...record(1, 4, 4), begin: '2026-03-04 15:00:00', end: '2026-03-04 17:00:00' }
  const { moves, rows, bar, event } = chart([short], { more: { type: 'datetime' } })
  const { start, stop } = event(1)
  for (const [how, to] of [['end', 102], ['end', 90], ['start', 98], ['start', 110]]) {
    moves.pick(press(100, 50), bar(1), rows[0], how)
    pointer('pointermove', 150, 50)
    pointer('pointermove', to, 50)
    assert.deepEqual({ ...moves.moving.get(1) }, { start, stop }, `${how} ${to}`)
    pointer('pointercancel', 0, 0)
  }
})

test('a drag the server refuses: the bars go back, and nothing is offered to take back', async () => {
  const { moves, puts, rows, bar } = chart([record(1, 2, 3, [], [2]), record(2, 6, 8, [1])], { refuse: true })
  state.message = null
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 120, 50)
  pointer('pointerup', 120, 50)
  await settled()
  assert.equal(puts.length, 1)
  assert.equal(moves.moving.size, 0)
  assert.equal(moves.busy(), false)
  assert.equal(state.message, null)
  moves.pick(press(100, 50), bar(1), rows[0]) // and it can be tried again
  pointer('pointermove', 110, 50)
  assert.equal(moves.moving.size, 2)
  pointer('pointercancel', 0, 0)
})

test('a drag to another row gives the record that row, also when its times stay', async () => {
  const { moves, puts, rows, bar } = chart([record(1, 4, 5)])
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 100, 150)
  pointer('pointerup', 100, 150)
  await settled()
  assert.equal(puts[0][0].values.room, 'b')
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 110, 50)
  pointer('pointermove', 100, 50)
  pointer('pointerup', 100, 50) // back where it was
  await settled()
  assert.equal(puts.length, 1)
})

test('the keys: steps add up, rest before they are saved, and Escape takes them back', async () => {
  const { moves, puts, bar, event } = chart([record(1, 4, 5, [], [2]), record(2, 6, 8, [1])])
  const key = (name, more = { shiftKey: true }) => moves.key({ key: name, ...more }, bar(1))
  assert.equal(key('ArrowRight'), true)
  assert.equal(key('ArrowRight'), true)
  assert.equal(moves.moving.get(2).start, event(2).start + (2 * DAY))
  assert.equal(key('Escape'), true)
  assert.equal(moves.moving.size, 0)
  assert.equal(key('Escape'), false) // nothing under way: the key is somebody else's
  assert.equal(key('Enter'), false)
  assert.equal(key('ArrowRight', { shiftKey: true, ctrlKey: true }), false)
  assert.equal(key('ArrowRight', {}), false) // alone it goes through time
  assert.equal(moves.busy(), false)
  key('ArrowRight', { altKey: true }) // with Alt its end
  assert.equal(moves.moving.get(1).start, event(1).start)
  assert.equal(key('Enter'), true)
  await settled()
  assert.deepEqual(saved(puts[0]), { 1: [undefined, day(6)], 2: [day(7), day(9)] }) // its start is not written
  await moves.settle() // the bar lost the focus later: nothing more to save
  assert.equal(puts.length, 1)
})

test('the keys and a drag of moments go by the step the view names; whole days stay whole', () => {
  const hourly = { ...record(1, 2, 3), begin: '2026-03-02T08:00:00', end: '2026-03-02T09:00:00' }
  const steps = { month: DAY / 2 }
  const moved = (one, more) => {
    const { moves, bar, event, rows } = chart([one], { more })
    const from = event(1).start
    moves.key({ key: 'ArrowRight', shiftKey: true }, bar(1))
    const byKey = moves.moving.get(1).start - from
    moves.giveUp()
    moves.pick(press(100, 50), bar(1), rows[0])
    pointer('pointermove', 106, 50) // six tenths of a day
    const byDrag = moves.moving.get(1).start - from
    pointer('pointerup', 106, 50)
    return [byKey / DAY, byDrag / DAY]
  }
  assert.deepEqual(moved(hourly, { type: 'datetime' }), [1, 1])
  assert.deepEqual(moved(hourly, { type: 'datetime', steps }), [0.5, 0.5])
  assert.deepEqual(moved(record(1, 2, 3), { steps }), [1, 1])
})

test('the keys: held at what it waits for, one step the other way moves it at once', () => {
  const { moves, bar, event } = chart([record(1, 2, 3, [], [2]), record(2, 4, 5, [1])])
  for (let step = 0; step < 5; step += 1) {
    moves.key({ key: 'ArrowLeft', shiftKey: true }, bar(2))
  }
  assert.equal(moves.moving.get(2).start, event(2).start)
  moves.key({ key: 'ArrowRight', shiftKey: true }, bar(2))
  assert.equal(moves.moving.get(2).start, event(2).start + DAY)
  moves.giveUp()
})

test('the switch: off, only the one moves, a broken link is said, and the choice is kept for the person', async () => {
  const { moves, puts, rows, bar } = chart([record(1, 2, 3, [], [2]), record(2, 4, 5, [1])])
  await moves.setAlong(false)
  assert.deepEqual(asked[0], ['/api/models/res.users.settings/call/set_values', { args: [{ gantt_moves_waiting: false }] }])
  assert.equal(chart([]).moves.along.value, false) // the next chart opened knows it
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 130, 50)
  assert.deepEqual([...moves.moving.keys()], [1])
  pointer('pointerup', 130, 50)
  await settled()
  assert.deepEqual(puts, [[{ id: 1, alone: true }]])
})

test('the switch off: a bar that left the time shown is read for what its move breaks', async () => {
  const { moves, data } = chart([record(1, 28, 29, [], [2])])
  server = { 1: { ...record(1, 28, 29, [], [2]), end: '2026-04-02' }, 2: record(2, 30, 31, [1]) }
  data.events = [] // the move put it into the next month
  state.message = null
  await moves.warn(1, () => assert.fail('only that it was moved'), async () => {}, 'Moved')
  assert.match(state.message.text, /now beginning too early: 1/u)
  assert.equal(state.message.also.label, 'Move them along')
  server = {} // gone meanwhile, or no longer theirs to see
  let said = 0
  await moves.warn(1, () => (said += 1), async () => {}, 'Moved')
  assert.equal(said, 1)
})

test('a done one that waits stays where it is', async () => {
  const { moves, puts, rows, bar } = chart([record(1, 2, 3, [], [2]), record(2, 4, 5, [1], [], true)])
  moves.pick(press(100, 50), bar(1), rows[0])
  pointer('pointermove', 130, 50)
  pointer('pointerup', 130, 50)
  await settled()
  assert.deepEqual(Object.keys(saved(puts[0])), ['1'])
})
