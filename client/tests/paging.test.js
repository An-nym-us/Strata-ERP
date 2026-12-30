// Unit tests of paging through huge lists by record: past what one can scroll through, to the end
// and back to the start, with the pager knowing positions only where the whole count is known.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { loadComponent, moduleOf, sourceOf } from './component.js'
import { inTurn } from '../src/shared/in-turn.js'
import { passTurns, waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { computed, reactive, ref } = await import('vue')
const { api } = await import('../src/server/api.js')
const { setFormats } = await import('../src/server/moments.js')
const { parseXml } = await import('../src/views/xml.js')
const { CHUNK, MOST } = await import('../src/lists/longlist.js')

setFormats({ tz: 'America/Chicago' })

const listeners = new Map()
globalThis.window = {
  location: { hash: '' },
  addEventListener: (type, handler) => listeners.set(type, [...(listeners.get(type) || []), handler]),
  removeEventListener: (type, handler) => listeners.set(type, (listeners.get(type) || []).filter((one) => one !== handler)),
}

const listFile = new URL('../src/lists/ListView.vue', import.meta.url)
const searchStub = moduleOf("export function useSearch() { return globalThis.__listSearch() }")
const ListView = await loadComponent(listFile, { '../search/search.js': searchStub })
const { state } = await import('../src/shared/store.js')

const fields = {
  id: { name: 'id', label: 'ID', type: 'integer', sortable: true },
  name: { name: 'name', label: 'Name', type: 'char', required: true, sortable: true, searchable: true },
  active: { name: 'active', label: 'Active', type: 'boolean', sortable: true },
  amount: { name: 'amount', label: 'Amount', type: 'float', digits: 2, sortable: true },
}
const clone = (value) => JSON.parse(JSON.stringify(value))

// A server with the records 1 to `total`, made when asked for so that millions cost nothing here.
// It answers offset, from, until and last as the server does, and records every request.
function hugeScreen(total) {
  const asks = []
  let sizeNow = total
  const view = reactive({ text: '', filters: [], group: '', order: '', kind: 'list', chart: '', table: '', at: '', scale: '', tint: '', rows: '', within: '', withinName: '', custom: '', offset: 0, top: 0, range: '', end: false })
  const recordOf = (id) => ({ id, name: `n${id}`, active: true, amount: 0 })
  const subset = (domain) => {
    const one = (domain || []).find((item) => Array.isArray(item) && item[0] === 'id' && item[1] === 'in')
    return one ? one[2].filter((id) => Number.isInteger(id) && id >= 1 && id <= sizeNow) : null
  }
  const search = (body) => {
    const ids = subset(body.domain)
    const size = ids ? ids.length : sizeNow
    const limit = body.limit === undefined ? size : body.limit
    const atId = (id) => (ids ? ids.indexOf(id) : id >= 1 && id <= sizeNow ? id - 1 : -1)
    const idAt = (index) => (ids ? ids[index] : index + 1)
    let start
    let count
    let more
    if (body.last) {
      start = Math.max(0, size - limit)
      count = Math.min(limit, size)
      more = start > 0
    } else if (body.from !== undefined) {
      const at = atId(body.from)
      if (at < 0) {
        return { ids: [], records: [], more: false }
      }
      start = at
      count = Math.min(limit, size - at)
      more = at + count < size
    } else if (body.until === undefined) {
      start = body.offset || 0
      count = Math.max(0, Math.min(limit, size - start))
      more = start + count < size
    } else {
      const at = atId(body.until)
      if (at < 0) {
        return { ids: [], records: [], more: false }
      }
      start = Math.max(0, at - limit)
      count = at - start
      more = start > 0
    }
    const found = Array.from({ length: count }, (_, index) => idAt(start + index))
    return body.fields ? { ids: found, records: found.map(recordOf), more } : { ids: found, more }
  }
  const ask = async (model, action, body) => {
    asks.push({ action, body: clone(body) })
    if (action === 'search') {
      return search(body)
    }
    if (action === 'count') {
      const ids = subset(body.domain)
      const size = ids ? ids.length : sizeNow
      return { count: body.limit ? Math.min(size, body.limit) : size }
    }
    if (action === 'default_get') {
      return { values: {} }
    }
    if (action === 'unlink') {
      sizeNow -= body.ids.length
      return {}
    }
    throw new Error(`the paging list asked something else: ${action}`)
  }
  api.model = ask
  const kept = []
  const grouping = ref(null)
  globalThis.__listSearch = () => ({
    typing: { words: () => [] },
    view,
    domain: () => [],
    grouping: computed(() => grouping.value),
    keep: (how) => kept.push([how || 'push', view.range]),
    follow: () => {},
    open: async () => {},
    live: { begin: () => {}, ask: (...asked) => api.model(...asked), state: { lit: new Set() } },
  })
  const props = {
    action: { id: 1, active: 0, res_model: 'm', name: 'Records', names: { uid: 1 }, context: {} },
    screens: { fields, list: parseXml('<list editable="bottom"><field name="name"/><field name="active"/><field name="amount"/></list>'), may: { read: true, write: true, create: true, unlink: true }, actions: [] },
    trail: { action: 1, record: '', links: [], from: null },
    kind: 'list',
    crumbs: [],
  }
  const {warn} = console
  console.warn = () => {}
  let given
  try {
    given = ListView.setup(props)
  } finally {
    console.warn = warn
  }
  const searches = () => asks.filter(({ action }) => action === 'search').map(({ body }) => body)
  const written = () => given.rows.value.filter((one) => one.kind === 'record' && one.record).map((one) => one.record)
  return { given, asks, view, searches, written, kept, grouping, setTotal: (next) => (sizeNow = next) }
}

test('paging past MOST asks from the last record held, never by an offset above MOST', async () => {
  const { given, asks, view, searches, written } = hugeScreen(15_000_000)
  view.offset = MOST - 10
  await given.load()
  await waitUntil(() => given.counted.count === 15_000_000 && !given.counted.more)
  await waitUntil(() => !given.rows.value.some((one) => one.kind === 'record' && !one.record))
  assert.equal(given.whole.value.positioned, true)
  assert.equal(given.long.value, true)
  await given.turn(1)
  const all = searches()
  assert.ok(all.every((body) => body.offset === undefined || body.offset <= MOST))
  assert.ok(asks.some(({ action, body }) => action === 'search' && body.offset === MOST - 30))
  const moved = all.at(-1)
  assert.equal(moved.from, MOST)
  assert.equal(moved.offset, undefined)
  assert.equal(moved.until, undefined)
  assert.equal(moved.limit, CHUNK + 1)
  assert.equal(given.whole.value.base, MOST)
  assert.ok(!written().some((record) => record.id === MOST)) // the record `from` starts at is left out
  assert.equal(written()[0].id, MOST + 1)
  assert.equal(view.offset, MOST + 10)
  assert.deepEqual([given.shown.value.first, given.shown.value.last], [MOST + 10, MOST + 30])
  assert.equal(given.positioned.value, true)
})

test('the end asks for the last records, up from it asks until, and the start asks offset 0', async () => {
  const { given, view, searches, written } = hugeScreen(15_000_000)
  await given.load()
  await waitUntil(() => given.counted.count === 10000 && given.counted.more)
  await given.countThem()
  assert.deepEqual([given.counted.count, given.counted.more], [15_000_000, false])
  await given.toEnd()
  const ended = searches().at(-1)
  assert.equal(ended.last, true)
  assert.equal(ended.limit, CHUNK)
  assert.equal(ended.offset, undefined)
  assert.equal(ended.from, undefined)
  assert.equal(ended.until, undefined)
  assert.equal(view.end, true)
  assert.equal(view.offset, 15_000_000 - CHUNK)
  assert.equal(given.positioned.value, true)
  assert.deepEqual([given.shown.value.first, given.shown.value.last], [15_000_000 - CHUNK, 15_000_000])
  assert.equal(written()[0].id, 15_000_000 - CHUNK + 1)
  assert.equal(written().at(-1).id, 15_000_000)
  await given.toggleAll()
  const ids = searches().at(-1)
  assert.equal(ids.from, 15_000_000 - CHUNK + 1)
  assert.equal(ids.limit, MOST)
  assert.equal(ids.fields, undefined)
  assert.equal(given.selected.size, CHUNK)
  assert.equal(given.allPicked.value, true)
  let prevented = false
  await given.wheeled({ deltaY: -120, preventDefault: () => (prevented = true) })
  assert.equal(prevented, true) // scrolling up from the end asks for what lies before the first record held
  const up = searches().at(-1)
  assert.equal(up.until, 15_000_000 - CHUNK + 1)
  assert.equal(up.offset, undefined)
  assert.equal(given.whole.value.base, 15_000_000 - (2 * CHUNK))
  assert.equal(given.whole.value.positioned, true)
  assert.equal(given.whole.value.ends, true)
  assert.equal(view.end, false)
  assert.equal(written()[0].id, 15_000_000 - (2 * CHUNK) + 1)
  assert.equal(given.selected.size, CHUNK) // what was picked stays picked while paging
  assert.ok(given.selected.has(15_000_000))
  await given.toStart()
  const start = searches().at(-1)
  assert.equal(start.offset, 0)
  assert.equal(start.from, undefined)
  assert.equal(start.until, undefined)
  assert.equal(start.last, undefined)
  assert.equal(view.offset, 0)
  assert.equal(view.end, false)
  assert.equal(given.whole.value.base, 0)
})

test('at the end without a whole count the pager gives no place, and counting them all gives it one', async () => {
  const { given, view, searches } = hugeScreen(5_000_000)
  await given.load()
  await waitUntil(() => given.counted.count === 10000 && given.counted.more)
  assert.equal(given.positioned.value, true)
  await given.toEnd()
  assert.equal(searches().at(-1).last, true)
  assert.equal(given.positioned.value, false)
  assert.equal(view.end, true)
  assert.ok(view.offset > 0)
  assert.deepEqual([given.counted.count, given.counted.more], [10000, true])
  assert.equal(given.whole.value.base, 0) // only its own window's start: not a place in the search
  assert.equal(given.whole.value.total, CHUNK)
  await given.turn(-1)
  assert.equal(searches().at(-1).until, 5_000_000 - CHUNK + 1)
  assert.equal(given.whole.value.positioned, false)
  assert.equal(given.whole.value.total, 2 * CHUNK)
  assert.equal(view.end, true)
  assert.equal(given.positioned.value, false)
  assert.deepEqual([given.counted.count, given.counted.more], [10000, true]) // no number that would be wrong
  await given.countThem()
  assert.deepEqual([given.counted.count, given.counted.more], [5_000_000, false])
  assert.equal(given.positioned.value, true)
  assert.equal(given.whole.value.base, 5_000_000 - (2 * CHUNK))
  assert.equal(given.whole.value.total, 5_000_000)
  assert.deepEqual([given.shown.value.first, given.shown.value.last], [5_000_000 - (2 * CHUNK), 5_000_000 - (2 * CHUNK) + 20])
  assert.equal(view.offset, 5_000_000 - (2 * CHUNK))
})

test('the buttons through a list stand beside the count on a computer and after the last card on a phone, and the table hears scrolling up', () => {
  const source = sourceOf(listFile)
  const wired = ':short="Boolean(range)" :prev="canPrev" :next="canNext" @start="toStart" @turn="turn" @end="toEnd"></list-pages>'
  assert.ok(source.includes(`<list-pages v-if="!device.phone" ${wired}`))
  const cards = source.indexOf('<list-cards ')
  const pages = source.indexOf(`<nav v-if="!grouping && (long || canPrev || canNext)" class="cards-pages" :aria-label="t('Pages')"><list-pages ${wired}`)
  assert.ok(cards > 0 && pages > cards)
  assert.match(source, /@wheel="wheeled"/u)
  assert.match(source, /<template v-if="positioned">/u)
  const buttons = sourceOf(new URL('../src/lists/ListPages.vue', import.meta.url))
  const each = buttons.match(/<button .*<\/button>/gu)
  const said = [`@click="$emit('start')">⇤<`, `@click="$emit('turn', -1)">‹<`, `@click="$emit('turn', 1)">›<`, `@click="$emit('end')">⇥<`]
  assert.deepEqual(said.map((one, at) => each[at].includes(one)), [true, true, true, true])
  assert.deepEqual(each.map((one) => /:disabled="(!\w+)"/u.exec(one)?.[1]), [undefined, '!prev', '!next', undefined])
  assert.deepEqual(each.map((one) => one.includes('v-if="!short"')), [true, false, false, true], 'where only pages are turned there is no way to the ends')
  const activities = sourceOf(new URL('../src/chatter/ActivityView.vue', import.meta.url))
  assert.match(activities, /<list-pages v-if="!device\.phone" short :prev="earlier" :next="later" @turn="turn">/u)
  assert.match(activities, /<nav v-if="device\.phone && \(earlier \|\| later\)" class="cards-pages"[^>]*><list-pages short :prev="earlier" :next="later" @turn="turn">/u)
})

test('an address that says the end comes back to the last records, and a quiet reload stays there', async () => {
  const { given, view, searches } = hugeScreen(15_000_000)
  await given.load()
  await waitUntil(() => given.counted.count === 10000 && given.counted.more)
  await given.countThem()
  view.end = true
  view.offset = 1
  view.top = 0
  await given.load()
  assert.equal(searches().at(-1).last, true)
  assert.equal(view.end, true)
  assert.equal(given.whole.value.positioned, true)
  assert.equal(given.whole.value.base, 15_000_000 - CHUNK)
  assert.equal(given.shown.value.last, 15_000_000)
  given.toggle(15_000_000)
  await given.load(true)
  assert.equal(searches().at(-1).last, true)
  assert.equal(given.whole.value.base, 15_000_000 - CHUNK)
  assert.ok(given.selected.has(15_000_000)) // a quiet reload at the end keeps what was picked
})

test('an exact count from another search is not taken for the end of this one', async () => {
  const { given, view, searches, setTotal } = hugeScreen(500)
  await given.load()
  await waitUntil(() => given.counted.count === 500 && !given.counted.more)
  setTotal(15_000_000)
  view.order = 'name'
  await given.toEnd()
  assert.equal(searches().at(-1).last, true)
  assert.equal(given.positioned.value, false)
  assert.equal(view.end, true)
  await waitUntil(() => given.counted.count === 10000 && given.counted.more)
  assert.equal(given.positioned.value, false) // the count now says only 10,000+, not where the last page stands
})

test('a list whose whole count is known does not turn past its last record', async () => {
  const { given, searches } = hugeScreen(100)
  await given.load()
  await waitUntil(() => given.counted.count === 100 && !given.counted.more)
  await waitUntil(() => !given.rows.value.some((one) => one.kind === 'record' && !one.record))
  assert.equal(given.long.value, false) // one screen's worth: all drawn
  assert.equal(given.canNext.value, false)
  await given.turn(1)
  assert.ok(!searches().some((body) => body.from !== undefined || body.until !== undefined || body.last === true))
})

test('a live change at a known end moves the last page and its count together', async () => {
  const { given, view, searches, setTotal } = hugeScreen(15_000_000)
  await given.load()
  await waitUntil(() => given.counted.count === 10000 && given.counted.more)
  await given.countThem()
  await given.toEnd()
  await waitUntil(() => given.whole.value.base === 15_000_000 - CHUNK)
  setTotal(15_000_010)
  await given.load(true)
  await waitUntil(() => given.counted.count === 15_000_010 && !given.counted.more)
  assert.equal(searches().at(-1).last, true)
  assert.equal(given.whole.value.base, 15_000_010 - CHUNK)
  assert.equal(given.whole.value.total, 15_000_010)
  assert.equal(given.shown.value.last, 15_000_010)
  assert.equal(view.offset, 15_000_010 - CHUNK)
  assert.equal(view.end, true)
})

// ---- a part of the list by its places (ranges.js) ------------------------------------------------------

const idsOf = (records) => records.map((record) => record.id)
const shownIn = ({ given }) => [given.shown.value.first + 1, given.shown.value.last]
// A list of `total` records that shows the places typed, once all it asks for by itself is there.
async function rangeOf(total, text) {
  const screen = hugeScreen(total)
  await screen.given.load()
  await screen.given.choosePlaces(text)
  const { given } = screen
  await waitUntil(() => given.whole.value.ids || !given.whole.value.more || given.whole.value.loaded.size >= given.shown.value.last - given.shown.value.first)
  return screen
}

test('places typed show those records and no other, and the address says which', async () => {
  const screen = await rangeOf(2000, '100-500')
  const { given, view, searches, kept } = screen
  assert.deepEqual(shownIn(screen), [100, 500])
  assert.equal(given.whole.value.ids.length, 401)
  assert.deepEqual([given.whole.value.ids[0], given.whole.value.ids.at(-1)], [100, 500])
  assert.deepEqual([view.range, view.offset], ['100-500', 99])
  assert.deepEqual(kept.at(-1), ['push', '100-500'])
  assert.ok(searches().every((body) => body.limit <= 401), 'no more is asked for than is shown')
  assert.deepEqual(given.counted.count, 2000, 'how many there are in all is still said')
  assert.equal(screen.written()[0].id, 100)
  // One place is one record, and a range typed backwards is turned round.
  await given.choosePlaces('500')
  assert.deepEqual([shownIn(screen), idsOf(screen.written())], [[500, 500], [500]])
  await given.choosePlaces('20-11')
  assert.deepEqual([shownIn(screen), idsOf(screen.written())], [[11, 20], [11, 12, 13, 14, 15, 16, 17, 18, 19, 20]])
})

test('what names no place leaves the list as it was, and what lies past the end is cut to it', async () => {
  const screen = await rangeOf(120, '11-20')
  const { given, asks, searches } = screen
  const before = asks.length
  await inTurn(['0', '0-5', 'ten', '', '-', '1.5', '1-2-3'], (text) => given.choosePlaces(text))
  assert.deepEqual([shownIn(screen), screen.view.range, asks.length], [[11, 20], '11-20', before])
  await given.choosePlaces('101-9000')
  assert.deepEqual([shownIn(screen), idsOf(screen.written()).at(-1)], [[101, 120], 120])
  await given.choosePlaces('3000-4000')
  assert.deepEqual([shownIn(screen), idsOf(screen.written())], [[120, 120], [120]])
  assert.ok(searches().every(({ offset }) => !offset || offset < 120), 'nothing is asked for past an end that is known')
  // Where only "10,000+" is known the server is asked, and the end is the same.
  const many = await rangeOf(12000, '13000-14000')
  assert.deepEqual([shownIn(many), idsOf(many.written()), many.view.range], [[12000, 12000], [12000], '12000'])
  assert.deepEqual(many.kept.at(-1), ['replace', '12000'])
})

test('the arrows go on by as many as are shown, and stop at both ends', async () => {
  const screen = await rangeOf(1200, '1-500')
  const { given } = screen
  assert.deepEqual([given.canPrev.value, given.canNext.value], [false, true])
  await given.turn(1)
  assert.deepEqual(shownIn(screen), [501, 1000])
  await given.turn(1)
  assert.deepEqual([shownIn(screen), given.canNext.value], [[1001, 1200], false])
  await given.turn(1)
  assert.deepEqual(shownIn(screen), [1001, 1200])
  await given.turn(-1)
  assert.deepEqual(shownIn(screen), [501, 1000], 'as many as were asked for, not as were left at the end')
  await given.choosePlaces('100-500')
  let isPrevented = false
  await given.wheeled({ deltaY: -120, preventDefault: () => (isPrevented = true) })
  assert.deepEqual([isPrevented, shownIn(screen)], [false, [100, 500]], 'scrolling up does not leave the range')
  await given.turn(-1)
  assert.deepEqual([shownIn(screen), given.canPrev.value], [[1, 401], false])
  await given.leavePlaces()
  assert.deepEqual([screen.view.range, screen.view.offset, given.whole.value.base, given.shown.value.first], ['', 0, 0, 0])
  await waitUntil(() => given.whole.value.total === 1200)
})

test('all of 1-500 picked and deleted are those 500, whatever the list finds besides', async () => {
  const screen = await rangeOf(2000, '1-500')
  const { given, asks } = screen
  await given.toggleAll()
  assert.deepEqual([given.selected.size, given.allPicked.value, Math.max(...given.selected)], [500, true, 500])
  await given.load(true) // somebody else saved something
  assert.deepEqual([given.selected.size, given.allPicked.value], [500, true], 'those picked stay picked')
  const done = given.removeSelected()
  await waitUntil(() => state.question)
  assert.match(state.question.title, /Delete 500 record/u)
  state.question.reply(true)
  await done
  const [deleted, ...more] = asks.filter(({ action }) => action === 'unlink')
  assert.deepEqual([deleted.body.ids.length, new Set(deleted.body.ids).size, Math.max(...deleted.body.ids), more.length], [500, 500, 500, 0])
  assert.deepEqual([given.selected.size, shownIn(screen)], [0, [1, 500]], 'the next 500 stand there now, none of them picked')
})

test('all are picked at once although their ids are not there yet, and a file of those shown has no other', async () => {
  const screen = hugeScreen(2000)
  const { given } = screen
  await given.load()
  const showing = given.choosePlaces('201-700')
  await waitUntil(() => given.whole.value.base === 200)
  await Promise.all([showing, given.toggleAll()])
  assert.deepEqual([given.selected.size, Math.min(...given.selected), Math.max(...given.selected)], [500, 201, 700])
  assert.deepEqual([...(await given.idsShown())], Array.from({ length: 500 }, (_, at) => at + 201))
})

test('a record two million down is found by its place without the ids above it, and looked at again by itself', async () => {
  const screen = await rangeOf(15_000_000, '2000000')
  const { given, searches } = screen
  assert.deepEqual([shownIn(screen), idsOf(screen.written())], [[2_000_000, 2_000_000], [2_000_000]])
  const far = searches().filter((body) => body.offset > 0 || body.from)
  assert.deepEqual(far.map(({ offset, from, limit }) => [offset, from, limit]), [[1_999_999, undefined, 1], [undefined, 2_000_000, 1]])
  await given.load(true)
  assert.deepEqual(searches().slice(far.length + 1).map(({ offset, from }) => [offset, from]), [[undefined, 2_000_000]])
  // A million asked for is the first 100,000 of them, which the counter says, and the arrows go on.
  await given.choosePlaces('3000001-4000000')
  assert.deepEqual(shownIn(screen), [3_000_001, 3_000_000 + MOST])
  assert.match(state.message.text, /100,000 records at a time/u)
  assert.ok(searches().every((body) => (body.limit ?? Infinity) <= MOST && !(body.fields && body.limit > CHUNK + 1)))
  await given.turn(1)
  assert.deepEqual(shownIn(screen), [3_000_001 + MOST, 3_000_000 + (2 * MOST)])
})

test('when others delete what a range holds it goes up to the last ones, and to nothing when none are left', async () => {
  const screen = await rangeOf(1200, '1001-1200')
  const { given, view, setTotal } = screen
  setTotal(900)
  await given.load(true)
  assert.deepEqual([shownIn(screen), view.range], [[701, 900], '701-900'])
  setTotal(0)
  await given.load(true)
  assert.deepEqual([view.range, given.shown.value.last, given.counted.count], ['', 0, 0])
})

test('an address with places opens on them where it was scrolled to, and a grouped list has none', async () => {
  const { given, view, grouping, searches } = hugeScreen(2000)
  Object.assign(view, { range: '100-500', offset: 350, top: 351 })
  await given.load()
  await waitUntil(() => given.whole.value.ids)
  assert.deepEqual([given.shown.value.first + 1, given.shown.value.last], [100, 500])
  assert.ok(given.whole.value.loaded.get(251)?.id === 351)
  assert.ok(searches().every((body) => body.from === undefined))
  Object.assign(view, { range: '1-500', offset: 300, top: 301 })
  await given.load()
  assert.deepEqual([given.canPrev.value, given.canNext.value], [false, true], 'the arrows are for the records before and after, however far it is scrolled')
  grouping.value = { field: 'name', by: '' }
  assert.equal(given.range.value, null)
})

test('a list scrolled down that others empty is shown from its start, and is not asked for on and on', async () => {
  const { given, view, searches, setTotal } = hugeScreen(500)
  await given.load()
  await waitUntil(() => given.counted.count === 500 && !given.counted.more)
  view.offset = 300
  await given.load()
  assert.equal(given.shown.value.first, 300)
  setTotal(5)
  const before = searches().length
  await given.load(true)
  assert.deepEqual([view.offset, given.shown.value.last, given.counted.count], [0, 5, 5])
  assert.ok(searches().length - before <= 5)
})

// Counts are answered only once the function it gives is called: how many there are is said last. `isHeld(body)`: which counts.
function holdCounts(isHeld = () => true) {
  const answer = api.model
  let isLetGo = false
  api.model = async (...asked) => {
    await (asked[1] === 'count' && isHeld(asked[2]) && waitUntil(() => isLetGo))
    return answer(...asked)
  }
  return () => (isLetGo = true)
}

test('a list a little longer than what is read at first is filled to its end without a scroll', async () => {
  const { given } = hugeScreen(95)
  const sayCounts = holdCounts()
  await given.load()
  sayCounts()
  await waitUntil(() => given.whole.value.loaded.size === 95)
})

test('places typed while the end is still counted for the ones before are not overtaken by it', async () => {
  const { given, view } = hugeScreen(12000)
  await given.load()
  const sayCounts = holdCounts(({ limit }) => !limit)
  const past = given.choosePlaces('13000')
  await passTurns(5)
  await given.choosePlaces('1-5')
  sayCounts()
  await past
  assert.deepEqual([view.range, view.offset, given.shown.value.last], ['1-5', 0, 5])
})

test('those picked in a range stay picked although its ids come late, and one that is gone is not', async () => {
  const { given } = await rangeOf(2000, '1-500')
  await given.toggleAll()
  const answer = api.model
  let areAsked = false
  api.model = async (...asked) => {
    if (asked[1] === 'search' && !asked[2].fields) {
      areAsked = true
      await passTurns(20)
    }
    const found = await answer(...asked)
    return { ...found, ids: found.ids && found.ids.filter((id) => id !== 400) }
  }
  await given.load(true)
  assert.deepEqual([areAsked, given.selected.size, given.selected.has(400), given.selected.has(499)], [true, 499, false, true])
})

test('a range far down whose first record is deleted meanwhile is found by its place again', async () => {
  const { given, view, searches } = await rangeOf(15_000_000, '2000000-2000200')
  await waitUntil(() => given.whole.value.ids)
  const answer = api.model
  api.model = async (...asked) => {
    const found = await answer(...asked)
    if (asked[2].from === 2_000_000) {
      return { ids: [], records: [], more: false }
    }
    return asked[2].offset === 1_999_999 && asked[2].limit === 1 ? { ids: [2_000_001], more: true } : found
  }
  const before = searches().length
  await given.load(true)
  await waitUntil(() => given.whole.value.ids?.length === 201)
  assert.deepEqual([given.whole.value.ids[0], given.whole.value.ids.at(-1), view.range], [2_000_001, 2_000_201, '2000000-2000200'])
  // The one after it goes too, between the look at the records and that at their ids: those are found by the place.
  api.model = async (...asked) => (asked[2].from && !asked[2].fields ? { ids: [], more: false } : answer(...asked))
  await given.load(true)
  await waitUntil(() => given.whole.value.ids?.length === 201)
  assert.equal(searches().slice(before).filter(({ offset, limit }) => offset === 1_999_999 && limit === 201).length, 1)
})

test('a list that turns out long by its count leaves the address alone until somebody scrolls', async () => {
  const { given, kept } = hugeScreen(185)
  const sayCounts = holdCounts()
  await given.load()
  sayCounts()
  await waitUntil(() => given.whole.value.total === 185)
  await new Promise((done) => {
    setTimeout(done, 600) // longer than the place in sight waits before it is noted
  })
  assert.deepEqual(kept, [])
})
