// What is late in a Gantt chart: what the server is asked, what the strip tells, what "Move them" saves and what it leaves
// alone, and the chain that decides when a project ends.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { computed, nextTick, reactive } from 'vue'
import { loadComponent } from './component.js'
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { usePlan } = await import('../src/calendar/plan-reader.js')
const { state } = await import('../src/shared/store.js')
const { DAY, MOST, timesOf } = await import('../src/calendar/timeline.js')
const GanttStrip = await loadComponent(new URL('../src/calendar/GanttStrip.vue', import.meta.url))

const fields = { name: { type: 'char' }, begin: { type: 'date' }, end: { type: 'date' }, project: { type: 'many2one' }, over: { type: 'boolean' }, waits: { type: 'many2many' } }
const all = { start: 'begin', stop: 'end', before: 'waits', after: 'next', done: 'over', whole: 'project', type: 'date', firstStart: 'first', firstStop: 'last' }
const day = (at) => `2026-03-${String(at).padStart(2, '0')}`
const record = (id, begin, end, waits = [], next = [], project = 7, over = false) => ({ id, name: `task ${id}`, begin: day(begin), end: day(end), waits, next, over, project: { id: project, name: `project ${project}` } })
const NOW = timesOf(record(0, 10, 10), all).start // the tenth begins

let asked = []
let server = {}
let refuse = () => {} // throws for what the server refuses
beforeEach(() => {
  state.message = null
  refuse = () => {}
  asked = []
  server = {}
})
const answers = {
  search: ({ domain, order, limit }) => {
    const known = Object.values(server)
    if (domain[0][0] === 'id') {
      return { records: domain[0][2].map((id) => server[id]).filter(Boolean) }
    }
    if (order.includes('desc')) {
      return { records: known.filter((one) => one.project.id === domain[0][2]).sort((one, other) => other.end.localeCompare(one.end)).slice(0, limit) }
    }
    return { records: known.filter((one) => !one.over && (one.end < day(10) || (one.begin < day(10) && one.waits.length))).slice(0, limit) }
  },
  read_group: ({ domain }) => ({ groups: domain[0][2].map((id) => {
    const ends = Object.values(server).filter((one) => one.project.id === id).map((one) => one.end).sort()
    return [[id, `project ${id}`], ends.at(-1) || false, day(8)]
  }) }),
}
globalThis.fetch = async (path, { body }) => {
  const [, model, what] = /models\/([^/]+)\/(.+)$/u.exec(path)
  const said = JSON.parse(body)
  asked.push([model, what, said])
  refuse(what, said)
  return { ok: true, status: 200, json: async () => answers[what](said) }
}

async function planOf(records, { shown = records.map((one) => one.id), parts = all } = {}) {
  records.forEach((one) => (server[one.id] = one))
  const data = reactive({ events: [], now: NOW, open: null })
  const puts = []
  const live = []
  const ask = async (model, what, body) => {
    refuse(what, body)
    live.push(what)
    return answers[what](body)
  }
  const times = {
    data, fields, parts, model: 'task', names: computed(() => ['name', 'begin', 'end', 'waits', 'next', 'over', 'project']),
    search: { domain: () => [['shown', '=', true]], live: { ask } },
    put: async (changes) => {
      puts.push(changes)
      return async () => {}
    },
    load: async () => (data.events = [...data.events]),
  }
  const plan = usePlan(times)
  data.events = shown.map((id) => ({ id, record: server[id], ...timesOf(server[id], all) }))
  await nextTick()
  await new Promise((resolve) => {
    setTimeout(resolve, 20)
  })
  return { ...plan, puts, data, live, load: times.load }
}
const saved = (changes) => Object.fromEntries(changes.map(({ id, values }) => [id, [values.begin, values.end]]))

test('late: what is behind, what waits for it also off the screen, and the new end of the project', async () => {
  const late = await planOf([record(1, 4, 7, [], [2]), record(2, 9, 12, [1], [3]), record(3, 20, 22, [2]), record(4, 11, 12, [], [], 8), record(5, 1, 2, [], [], 7, true)], { shown: [2, 4, 5] })
  assert.deepEqual(late.plan.behind, [1, 2]) // one past its end, one that should have begun
  assert.deepEqual([...late.ghosts.value.keys()].sort(), [1, 2, 3])
  assert.equal(late.ends.value.length, 1)
  assert.equal(late.ends.value[0].name, 'project 7')
  assert.equal((late.ends.value[0].to - late.ends.value[0].stop) / DAY, 2)
  assert.deepEqual([...late.plan.wholes.keys()].sort(), [7, 8])
  assert.equal(late.trouble(late.data.events[0]).kind, 'unbegun')
  assert.equal(late.trouble(late.data.events[1]), null)
  assert.equal(late.trouble(late.data.events[2]), null) // done
  assert.deepEqual(late.live, ['search', 'read_group']) // both are followed, so a change of somebody else's shows
})

test('late: "Move them" saves every one at once, each with what the screen showed of it; nothing is saved before', async () => {
  const late = await planOf([record(1, 4, 7, [], [2]), record(2, 9, 12, [1])])
  assert.equal(late.puts.length, 0)
  assert.equal(asked.some(([, what]) => what === 'write'), false)
  await late.accept()
  assert.deepEqual(saved(late.puts[0]), { 1: [undefined, day(9)], 2: [day(11), day(14)] }) // the first has begun: its start is not written
  assert.deepEqual(late.puts[0].map((one) => one.was), [{ begin: day(4), end: day(7), over: false, waits: [] }, { begin: day(9), end: day(12), over: false, waits: [1] }])
})

test('late: "Not now" takes the outlines away and keeps what is known', async () => {
  const late = await planOf([record(1, 4, 7)])
  assert.equal(late.ghosts.value.size, 1)
  late.plan.hidden = true
  assert.equal(late.ghosts.value.size, 0)
  assert.equal(late.trouble(late.data.events[0]).kind, 'late') // the bar still says so
})

test('late: the clock going past an end reads the chart again, once, and only then', async () => {
  const late = await planOf([record(1, 9, 10)])
  assert.equal(late.ghosts.value.size, 0)
  const go = async (now) => {
    const { events } = late.data
    late.data.now = now
    await nextTick()
    await new Promise((resolve) => {
      setTimeout(resolve, 20)
    })
    return late.data.events !== events
  }
  assert.equal(await go(NOW + DAY), false) // it ends at this moment: not past it yet
  assert.equal(await go(NOW + DAY + 1), true)
  assert.deepEqual([...late.ghosts.value.keys()], [1])
  assert.equal(await go(NOW + DAY + 2), false)
})

test('late: a view that does not say what is done asks nothing about it', async () => {
  const late = await planOf([record(1, 4, 7)], { parts: { ...all, done: '', whole: '' } })
  assert.deepEqual(late.live, [])
  assert.deepEqual(late.plan.behind, [])
  assert.equal(late.trouble(late.data.events[0]), null)
})

test('late: more than can be worked out are counted, and nothing is offered', async () => {
  const late = await planOf([...Array.from({ length: MOST }, (_, at) => record(at + 1, 1, 2)), record(MOST + 1, 9, 12, [1])], { shown: [1] })
  assert.equal(late.plan.many, true)
  assert.equal(late.plan.moves.size, 0)
  assert.equal(late.plan.behind.length, MOST) // the last should have begun, but is not past its end: whether it is behind is not known
  assert.deepEqual(late.behindDomain().find((one) => one[0] === 'over'), ['over', '=', false]) // too many to name each
  server = {}
  assert.deepEqual((await planOf([record(1, 4, 7)])).behindDomain(), [['id', 'in', [1]]])
  server = {}
  const everyOne = Array.from({ length: MOST }, (_, at) => record(at + 1, 1, 2))
  assert.equal((await planOf(everyOne, { shown: [1] })).behindDomain()[0][2].length, MOST) // as many as are known, each by its number: the done ones are not there
})

test('late: what cannot be worked out is said in the strip, and nothing stays of the search before', async () => {
  const late = await planOf([record(1, 4, 7, [], [2]), record(2, 14, 15, [1]), record(4, 14, 15, [], [], 8)], { shown: [1, 4] })
  assert.deepEqual([...late.plan.moves.keys()], [1, 2])
  const readAgain = async () => {
    await late.load()
    await new Promise((resolve) => {
      setTimeout(resolve, 20)
    })
  }
  refuse = (what, { domain }) => {
    if (domain[0][0] === 'id') {
      throw new Error('more wait for each other than can be read')
    }
  }
  await readAgain()
  assert.equal(late.plan.moves.size, 0) // nothing to accept
  assert.equal(late.ghosts.value.size, 0)
  assert.deepEqual(late.plan.behind, [1]) // that much is known
  assert.match(late.plan.failed, /cannot be reached|more wait/u)
  assert.deepEqual([...late.plan.wholes.keys()].sort(), [7, 8]) // the ends need none of it
  assert.equal(state.message, null) // said in the strip, not again and again in the bar of messages
  refuse = (what) => {
    throw new Error(what === 'search' ? 'away' : 'no ends')
  }
  await readAgain()
  assert.deepEqual([late.plan.failed, late.plan.behind, late.plan.wholes.size], ['away', [], 0])
  refuse = (what) => {
    if (what === 'read_group') {
      throw new Error('no ends')
    }
  }
  await readAgain()
  assert.deepEqual([late.plan.failed, late.plan.behind], ['no ends', [1]])
  refuse = () => {}
  await readAgain()
  assert.deepEqual([late.plan.failed, late.plan.moves.size, late.plan.wholes.size], ['', 2, 2])
})

test('the chain: what decides an end, read back as far as it goes, and off again by a second press', async () => {
  const late = await planOf([record(1, 11, 12, [], [3]), record(2, 11, 14, [], [3]), record(3, 15, 16, [1, 2])], { shown: [3] })
  await late.toggleChain(7)
  assert.deepEqual([...late.plan.chain], [3, 2])
  await late.toggleChain(7)
  assert.equal(late.plan.chain.size, 0)
  await late.toggleChain(99) // a project of which the person may see nothing
  assert.equal(late.plan.chain.size, 0)
})

const strip = (plan, ends) => GanttStrip.setup({ plan: { behind: [], moves: new Map(), many: false, ...plan }, ends, mayMove: true, accept: async () => {} })
const end = (id, stop, to) => ({ id, name: `p${id}`, stop: NOW + (stop * DAY), to: NOW + (to * DAY) })

test('the strip: how many are behind, three projects by name and the rest counted, and what else moves', () => {
  const said = strip({ behind: [1, 2], moves: new Map([[1, {}], [2, {}], [3, {}]]) }, [end(1, 0, 5), end(2, 0, 4), end(3, 0, 3), end(4, 0, 2), end(5, 0, 0)])
  assert.equal(said.head.value, '2 are behind')
  assert.deepEqual(said.told.value.map((one) => one.name), ['p1', 'p2', 'p3'])
  assert.equal(said.later.value.length, 4)
  assert.equal(said.pushed.value, 1)
  assert.equal(strip({ behind: [1] }, []).head.value, '1 is behind')
  assert.match(strip({ behind: [1, 2, 3], many: true }, []).head.value, /^3 or more/u)
  const unknown = strip({ failed: 'away' }, [])
  assert.deepEqual([unknown.head.value, unknown.listed.value], ['What is behind is not known', false])
  const maybe = strip({ many: true }, [])
  assert.deepEqual([maybe.head.value, maybe.listed.value], ['Some may be behind', true])
  assert.equal(strip({ behind: [1] }, []).listed.value, true)
})
