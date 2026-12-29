// Unit tests of paging through huge lists by record: past what one can scroll through, to the end
// and back to the start, with the pager knowing positions only where the whole count is known.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { loadComponent, moduleOf, sourceOf } from './component.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { computed, reactive } = await import('vue')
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
  const view = reactive({ text: '', filters: [], group: '', order: '', kind: 'list', chart: '', table: '', at: '', scale: '', tint: '', rows: '', within: '', withinName: '', custom: '', offset: 0, top: 0, end: false })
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
        return { ids: [], more: false }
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
        return { ids: [], more: false }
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
    throw new Error(`the paging list asked something else: ${action}`)
  }
  api.model = ask
  globalThis.__listSearch = () => ({
    view,
    domain: () => [],
    grouping: computed(() => null),
    keep: () => {},
    follow: () => {},
    open: async () => {},
    live: { begin: () => {}, ask, state: { lit: new Set() } },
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
  return { given, asks, view, searches, written, setTotal: (next) => (sizeNow = next) }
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
  const wired = ':prev="canPrev" :next="canNext" @start="toStart" @turn="turn" @end="toEnd"></list-pages>'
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
