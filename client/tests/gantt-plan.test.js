// What a Gantt chart works out about records that wait for each other: what moves along and how far, what is late, what that
// pushes back, and what is read from the server to know it.
import assert from 'node:assert/strict'
import { test } from 'node:test'
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { carriedBy, chainTo, delayFrom, earliestOf, endsAfter, endTexts, forecast, isDone, knowsDone, lateText, movedText, nodeOf, troubleOf } = await import('../src/calendar/plan.js')
const { readLinked } = await import('../src/calendar/plan-reader.js')
const { DAY, firstTimesOf, ganttRows, HOUR, MINUTE, placeIn, pushedBy, timesOf } = await import('../src/calendar/timeline.js')

const D0 = Date.UTC(2026, 2, 2) // a Monday

// Nodes from { id: [start, stop, [what it waits for], done] }, in days from D0; `next` is worked out.
function nodesOf(all, unit = DAY) {
  const nodes = new Map(Object.entries(all).map(([id, [start, stop, before = [], done = false]]) => [Number(id), { id: Number(id), record: { id: Number(id), name: `task ${id}` }, start: start === null ? null : D0 + (start * unit), stop: start === null ? null : D0 + (stop * unit), whole: false, done, before, next: [] }]))
  nodes.forEach((node) => node.before.forEach((id) => nodes.has(id) && nodes.get(id).next.push(node.id)))
  return nodes
}
const moved = (list) => Object.fromEntries([...list].map(({ id, start, stop }) => [id, [(start - D0) / DAY, (stop - D0) / DAY]]))
const to = (start, stop) => ({ start: D0 + (start * DAY), stop: D0 + (stop * DAY) })

test('moving along: every one that waits keeps its gap, later and earlier, and what waits for it in turn', () => {
  const nodes = nodesOf({ 1: [0, 2], 2: [3, 5, [1]], 3: [5, 6, [2]], 4: [9, 10] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(2, 4))), { 2: [5, 7], 3: [7, 8] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(-1, 1))), { 2: [2, 4], 3: [4, 5] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(0, 3))), { 2: [4, 6], 3: [6, 7] }) // its end was pulled
  assert.deepEqual(moved(carriedBy(nodes, 1, to(1, 2))), {}) // only its start: its end is what they wait for
  assert.deepEqual(moved(carriedBy(nodes, 3, to(8, 9))), {}) // what it waits for stays
})

test('moving along: earlier no further than what else it waits for ends', () => {
  const nodes = nodesOf({ 1: [2, 4], 2: [0, 5], 3: [6, 8, [1, 2]], 4: [8, 9, [3]] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(-1, 1))), { 3: [5, 7], 4: [7, 8] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(3, 5))), { 3: [7, 9], 4: [9, 10] })
  const tight = nodesOf({ 1: [2, 4], 2: [0, 6], 3: [5, 8, [1, 2]] }) // begins too early already
  assert.deepEqual(moved(carriedBy(tight, 1, to(0, 2))), {})
  const over = nodesOf({ 1: [2, 4], 2: [0, 5, [], true], 3: [6, 8, [1, 2]] }) // what is done holds up nobody
  assert.deepEqual(moved(carriedBy(over, 1, to(-1, 1))), { 3: [3, 5] })
})

test('moving along: two ways to one record move it once, as far as the further of them', () => {
  const nodes = nodesOf({ 1: [0, 1], 2: [1, 2, [1]], 3: [4, 5, [1]], 4: [6, 7, [2, 3]] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(3, 4))), { 2: [4, 5], 3: [7, 8], 4: [9, 10] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(-2, -1))), { 2: [-1, 0], 3: [2, 3], 4: [4, 5] })
})

test('moving along: not what is done, not what has no dates, and a round does not go on for ever', () => {
  const nodes = nodesOf({ 1: [0, 1], 2: [1, 2, [1], true], 3: [2, 3, [2]], 4: [null, null, [1]], 5: [6, 7, [4]] })
  assert.deepEqual(moved(carriedBy(nodes, 1, to(3, 4))), {})
  assert.deepEqual(moved(carriedBy(nodes, 2, to(3, 4))), {}) // a done one is put right by itself
  const round = nodesOf({ 1: [0, 1, [3]], 2: [1, 2, [1]], 3: [2, 3, [2]] })
  assert.doesNotThrow(() => carriedBy(round, 1, to(3, 4)))
  assert.doesNotThrow(() => forecast(round, D0 + (9 * DAY)))
  const behind = nodesOf({ 1: [0, 1], 2: [1, 2, [1, 99]] }) // 99 was not given: hidden, or archived
  assert.deepEqual(moved(carriedBy(behind, 1, to(1, 2))), { 2: [2, 3] })
  const without = nodesOf({ 1: [0, 5], 2: [1, 2, [1], true] })
  assert.deepEqual(pushedBy(without, 1), []) // the older way, with the switch off, leaves it as well
})

test('the earliest a record may begin: when the last of what it waits for ends', () => {
  const nodes = nodesOf({ 1: [0, 2], 2: [0, 4], 3: [0, 9, [], true], 4: [6, 7, [1, 2, 3]], 5: [1, 2, [2]], 6: [0, 1] })
  assert.equal(earliestOf(nodes, 4), D0 + (4 * DAY))
  assert.equal(earliestOf(nodes, 5), D0 + DAY) // too early already: no earlier
  assert.equal(earliestOf(nodes, 6), -Infinity)
  assert.equal(earliestOf(nodes, 99), -Infinity)
})

test('late: one under way is longer by whole days, and pushes what waits, each with its gap', () => {
  const nodes = nodesOf({ 1: [0, 2], 2: [3, 5, [1]], 3: [5, 6, [2]], 4: [0, 1, [], true], 5: [8, 9] })
  assert.deepEqual(moved(forecast(nodes, D0 + (3.5 * DAY)).values()), { 1: [0, 4], 2: [5, 7], 3: [7, 8] })
  assert.deepEqual(moved(forecast(nodes, D0 + (2 * DAY)).values()), {}) // its end is now: not late yet
  assert.deepEqual(moved(forecast(nodes, D0 + DAY).values()), {})
})

test('late: one that should have begun waits whole behind what it waits for; one done earlier than planned holds up nobody', () => {
  const nodes = nodesOf({ 1: [0, 6], 2: [2, 4, [1]] }) // 1 is in time, but 2 cannot have begun
  assert.deepEqual(moved(forecast(nodes, D0 + (3 * DAY)).values()), { 2: [6, 8] })
  assert.deepEqual(moved(forecast(nodes, D0 + DAY).values()), {}) // it may yet be put right by hand
  const done = nodesOf({ 1: [0, 6, [], true], 2: [2, 4, [1]] })
  assert.deepEqual(moved(forecast(done, D0 + (3 * DAY)).values()), {})
})

test('delays: whole days keep the hour of the day; within one day quarters of an hour do', () => {
  assert.equal(delayFrom(D0 + (10 * HOUR), D0 + (10 * HOUR) + MINUTE, false), 15 * MINUTE)
  assert.equal(delayFrom(D0 + (10 * HOUR), D0 + (10 * HOUR) + MINUTE, true), DAY)
  assert.equal(delayFrom(D0 + (10 * HOUR), D0 + DAY + MINUTE, false), DAY)
  assert.equal(delayFrom(D0 + (10 * HOUR), D0 + (9 * HOUR), false), 0)
})

test('what is said: how late, how far, and what stands on a bar', () => {
  const noon = D0 + (12 * HOUR)
  assert.equal(lateText(noon, noon + (30 * MINUTE)), 'Late')
  assert.equal(lateText(noon, noon + HOUR), '1 hour late')
  assert.equal(lateText(noon, noon + (5 * HOUR)), '5 hours late')
  assert.equal(lateText(noon, noon + DAY), '1 day late')
  assert.equal(lateText(D0 + DAY, D0 + (3 * DAY) + HOUR), '3 days late') // ended with Monday, now Thursday
  assert.equal(movedText(noon, noon), '')
  assert.equal(movedText(noon, noon + (7 * DAY)), '7 days later')
  assert.equal(movedText(noon, noon - DAY), '1 day earlier')
  assert.equal(movedText(noon, noon + (2 * HOUR)), '2 hours later')
  assert.equal(movedText(noon, noon - HOUR), '1 hour earlier')
  const event = { start: D0, stop: D0 + (2 * DAY) }
  const at = { start: D0 + DAY, stop: D0 + (4 * DAY) }
  assert.equal(troubleOf(event, at, D0 + (3 * DAY)).kind, 'late')
  assert.equal(troubleOf(event, at, D0 + DAY).kind, 'unbegun')
  assert.deepEqual(troubleOf(event, at, D0 - DAY), { kind: 'pushed', text: 'Will end 2 days later', short: '2 days later' })
  assert.equal(troubleOf(event, undefined, D0 + DAY), null)
  assert.equal(troubleOf(event, undefined, event.stop), null) // it ends this moment
})

test('done: by its field, or by full progress; a view that names neither says nothing is late', () => {
  assert.equal(knowsDone({ done: '', progress: '' }), false)
  assert.equal(knowsDone({ done: '', progress: 'part' }), true)
  assert.equal(isDone({ ended: '2026-03-02 10:00:00' }, { done: 'ended', progress: '' }), true)
  assert.equal(isDone({ ended: false }, { done: 'ended', progress: '' }), false)
  assert.equal(isDone({ part: 99.9 }, { done: '', progress: 'part' }), false)
  assert.equal(isDone({ part: 100 }, { done: '', progress: 'part' }), true)
})

test('ends: what the moves do to each project, the one that suffers most first', () => {
  const nodes = nodesOf({ 1: [0, 4], 2: [0, 2], 3: [0, 3], 4: [0, 1] })
  const wholes = new Map([[7, { id: 7, name: 'Kitchen', stop: D0 + (5 * DAY) }], [8, { id: 8, name: 'Bath', stop: D0 + (3 * DAY) }], [9, { id: 9, name: 'Attic', stop: D0 + (9 * DAY) }]])
  const moves = new Map([[1, { id: 1, ...to(0, 6) }], [2, { id: 2, ...to(0, 5) }], [3, { id: 3, ...to(0, 8) }], [4, { id: 4, ...to(0, 2) }]])
  const of = { 1: 7, 2: 7, 3: 8, 4: 9 }
  assert.deepEqual(endsAfter(wholes, nodes, moves, (node) => of[node.id]).map((one) => [one.name, (one.to - one.stop) / DAY]), [['Bath', 5], ['Kitchen', 1], ['Attic', 0]])
  assert.deepEqual(endsAfter(wholes, nodes, moves, () => 0), [])
  const [now, was] = endTexts(D0 + (10 * HOUR), D0 + (9 * HOUR))
  assert.notEqual(now, was) // one day: told apart by the clock
  assert.equal(endTexts(D0 + DAY)[0], endTexts(D0 + (5 * HOUR))[0]) // midnight still ends the day before
})

test('the chain that decides an end: back along what ends last', () => {
  const nodes = nodesOf({ 1: [0, 2], 2: [0, 3], 3: [3, 5, [1, 2]], 4: [5, 6, [3, 99]], 5: [0, 9] })
  assert.deepEqual(chainTo(nodes, 4), [4, 3, 2])
  assert.deepEqual(chainTo(nodes, 5), [5])
  assert.deepEqual(chainTo(nodes, 98), [])
  const round = nodesOf({ 1: [0, 1, [2]], 2: [1, 2, [1]] })
  assert.deepEqual(chainTo(round, 2), [2, 1])
})

const parts = { start: 'begin', stop: 'end', before: 'waits', after: 'next', done: 'over', type: 'datetime' }
const day = (at) => new Date(D0 + (at * DAY)).toISOString().slice(0, 19).replace('T', ' ')
// A server with these records: { id: [start, stop, waits, done] }; one that is `hidden` is not given. Notes what it was asked.
function serverOf(all, hidden = []) {
  const nodes = nodesOf(all)
  const asked = []
  const record = (id) => {
    const node = nodes.get(id)
    return { id, name: `task ${id}`, begin: node.start === null ? false : day((node.start - D0) / DAY), end: node.start === null ? false : day((node.stop - D0) / DAY), waits: node.before, next: node.next, over: node.done }
  }
  const read = async (ids) => {
    asked.push([...ids].sort((one, other) => one - other))
    return ids.filter((id) => nodes.has(id) && !hidden.includes(id)).map(record)
  }
  return { asked, read, record, start: (...ids) => new Map(ids.map((id) => [id, nodeOf(record(id), parts)])) }
}

test('reading: all that waits in turn and what each of those waits for, a level at a time, nothing twice', async () => {
  const server = serverOf({ 1: [0, 1], 2: [1, 2, [1]], 3: [1, 2, [1, 6]], 4: [2, 3, [2, 3]], 5: [0, 1], 6: [0, 1, [5]], 7: [0, 1, [6]] })
  const nodes = await readLinked(server.start(1), [1], server.read, parts)
  assert.deepEqual(server.asked, [[2, 3], [4, 6]]) // not 5 or 7: what else there is around 6 moves nothing here
  assert.deepEqual([...nodes.keys()].sort(), [1, 2, 3, 4, 6])
})

test('reading: what is not given is not asked for again, and nothing is followed from what is done or has no dates', async () => {
  const server = serverOf({ 1: [0, 1], 2: [1, 2, [1]], 3: [1, 2, [1], true], 4: [2, 3, [3]], 5: [null, null, [1]], 6: [2, 3, [5]] }, [2])
  const nodes = await readLinked(server.start(1), [1], server.read, parts)
  assert.deepEqual(server.asked, [[2, 3, 5]])
  assert.equal(nodes.get(2), null)
  await readLinked(nodes, [1], server.read, parts)
  assert.equal(server.asked.length, 1)
})

test('reading: for what is late, back to what holds it up and on from every one of those that is late', async () => {
  const all = { 1: [0, 1], 2: [1, 5, [1]], 3: [6, 7, [1]], 4: [7, 8, [3]] }
  const server = serverOf(all)
  const nodes = await readLinked(server.start(2), [2], server.read, parts, D0 + (3 * DAY))
  assert.deepEqual([...nodes.keys()].sort(), [1, 2, 3, 4]) // 1 is late too, so 3 and 4 matter
  const early = serverOf(all)
  assert.deepEqual([...(await readLinked(early.start(2), [2], early.read, parts, D0)).keys()].sort(), [1, 2])
})

test('reading: one first met as what holds up is followed on once it turns out to move itself', async () => {
  const server = serverOf({ 1: [0, 1], 2: [1, 2, [1, 4]], 3: [1, 2, [1]], 4: [2, 3, [3]], 5: [3, 4, [4]] })
  const nodes = await readLinked(server.start(1), [1], server.read, parts)
  assert.ok(nodes.get(5)) // 4 is read for 2, and moves because of 3
})

test('reading: too many that wait for each other are refused in words, not worked at for ever', async () => {
  const read = async (ids) => ids.map((id) => ({ id, begin: day(0), end: day(1), waits: [], next: Array.from({ length: 10 }, (_, at) => (id * 10) + at) }))
  await assert.rejects(readLinked(new Map(await read([1]).then((all) => all.map((one) => [1, nodeOf(one, parts)]))), [1], read, parts), /More than 5000 records wait for each other here/u)
})

test('a chart: where a time stands, cut off at its edges, and none outside', () => {
  const window = { start: D0, stop: D0 + (10 * DAY) }
  assert.deepEqual(placeIn(window, 1000, to(1, 3)), { left: 100, width: 200, begins: true, ends: true })
  assert.deepEqual(placeIn(window, 1000, to(-2, 12)), { left: 0, width: 1000, begins: false, ends: false })
  assert.equal(placeIn(window, 1000, to(10, 11)), null)
  assert.equal(placeIn(window, 1000, to(-1, 0)), null)
  assert.equal(placeIn(window, 1000, to(1, 1), 6).width, 6)
})

test('a chart: a bar keeps its lane free for its outline, its first plan and the words beside it', () => {
  const window = { start: D0, stop: D0 + (10 * DAY) }
  const events = [{ id: 1, ...to(0, 1) }, { id: 2, ...to(2, 3) }, { id: 3, ...to(20, 21) }]
  const rowsWith = (takes) => ganttRows(events, window, 1000, () => [{ key: 'all' }], { lane: 40, pad: 5, least: 6, head: 20 }, takes)
  const [plain] = rowsWith(() => ({ times: [], beside: 0 }))
  assert.equal(plain.lanes, 1)
  assert.equal(plain.height, 40 + 10 + 20)
  assert.equal(plain.bars.length, 2)
  assert.equal(rowsWith((event) => ({ times: event.id === 1 ? [to(1, 3)] : [], beside: 0 }))[0].lanes, 2)
  assert.equal(rowsWith((event) => ({ times: [], beside: event.id === 1 ? 150 : 0 }))[0].lanes, 2)
  const away = rowsWith((event) => ({ times: event.id === 3 ? [to(5, 6)] : [], beside: 0 }))[0].bars.find((bar) => bar.event.id === 3)
  assert.equal(away.away, true) // only its outline is in sight
})

test('the first plan: of a view that keeps one, and only where a record has it', () => {
  const kept = { start: 'begin', stop: 'end', firstStart: 'first', firstStop: 'last', type: 'datetime' }
  assert.deepEqual(firstTimesOf({ first: day(1), last: day(2) }, kept), timesOf({ begin: day(1), end: day(2) }, kept))
  assert.equal(firstTimesOf({ first: false, last: false, begin: day(1), end: day(2) }, kept), null)
  assert.equal(firstTimesOf({ first: day(1), last: day(2) }, { ...kept, firstStart: '', firstStop: '' }), null)
})
