// Unit tests of what a screen searches for (search.js): what it starts with, what stands as chips, what each press does to the
// conditions, and that the address says all of it, so that back, forward and a copied address find it again.
import assert from 'node:assert/strict'
import { mock, test } from 'node:test'
import { reactive } from 'vue'
import { createApp } from './drawing.js'
import { loadModule, moduleOf } from './component.js'
import { nextTurn } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.window = { location: { hash: '' }, addEventListener() {}, removeEventListener() {} }

const { setFormats } = await import('../src/server/moments.js')
const { parseXml } = await import('../src/views/xml.js')
const { state } = await import('../src/shared/store.js')
setFormats({ tz: 'UTC' })

const { useSearch } = await loadModule(new URL('../src/search/search.js', import.meta.url), {
  'vue-router': moduleOf('export const useRoute = () => globalThis.__route\nexport const useRouter = () => globalThis.__router'),
  '../server/live.js': moduleOf('export const useLive = () => ({ ask: async () => ({}), begin() {}, overtake() { globalThis.__overtaken = (globalThis.__overtaken || 0) + 1 }, follow() {} })'),
})

const fields = {
  id: { name: 'id', type: 'integer', searchable: true, sortable: true },
  name: { name: 'name', label: 'Name', type: 'char', searchable: true, sortable: true, stored: true },
  ref: { name: 'ref', label: 'Reference', type: 'char', searchable: true, sortable: true, stored: true },
  day: { name: 'day', label: 'Day', type: 'date', searchable: true, sortable: true, stored: true },
  partner_id: { name: 'partner_id', label: 'Customer', type: 'many2one', model: 'res.partner', searchable: true, sortable: true, stored: true },
}
const SEARCH = `<search>
  <field name="name" string="Order" filter_domain="['|', ('name', 'ilike', self), ('ref', 'ilike', self)]" filter_domain-json='["|",["name","ilike",{"field":"self"}],["ref","ilike",{"field":"self"}]]'/>
  <field name="partner_id"/>
  <filter name="mine" string="Mine" domain-json='[["ref","=","me"]]'/><filter name="late" string="Late" domain-json='[["ref","=","late"]]'/><separator/>
  <filter name="big" string="Big" domain-json='[["ref","=","big"]]'/>
  <filter name="when" string="Order Day" date="day"/>
  <filter name="by_customer" string="Customer" context-json='{"group_by":"partner_id"}'/><filter name="by_day" string="Day" context-json='{"group_by":"day"}'/>
</search>`

// The search of a screen at `query`, and every time it asked for its records. `router.push` changes the address as the browser does.
// `list`: what its list says of itself.
function screenAt(query = {}, { context = {}, saved = null, domain = [], kind = 'list', list = '', busy = () => false } = {}) {
  const loads = []
  const route = reactive({ name: 'action', params: { action: '5', trail: [] }, query, fullPath: '/a/5?0' })
  const went = []
  const go = (how) => async (to) => {
    went.push({ how, to })
    if (to.name === 'action' && !to.query.d) {
      Object.assign(route, { query: to.query, fullPath: `/a/5?${went.length}` })
    }
  }
  globalThis.__route = route
  globalThis.__router = { currentRoute: { value: route }, push: go('push'), replace: go('replace') }
  // The window's address is the router's, always.
  Object.defineProperty(globalThis.window.location, 'hash', { configurable: true, get: () => `#${route.fullPath}` })
  state.searches['sale.order'] = saved
  const screens = { fields, search: parseXml(SEARCH), list: parseXml(`<list ${list}><field name="name"/><field name="day"/></list>`) }
  const action = { id: 5, res_model: 'sale.order', kinds: ['list', 'graph'], domain, context, names: {} }
  let search = null
  const app = createApp({
    setup() {
      search = useSearch({ action, screens, trail: { action: 5, record: '', links: [], from: null }, kind })
      search.follow(() => loads.push(search.domain()), { busy })
      return () => null
    },
  })
  app.mount({})
  return { search, loads, route, went, leave: () => app.unmount() }
}
const wordsOn = (search) => search.facets.value.map((facet) => [facet.kind, facet.label, facet.words.map((one) => (typeof one === 'string' ? one : one.v ?? one.l ?? one.id))])

test('search: one set of filters is any of them, sets and words of other fields must hold as well', () => {
  const { search, leave } = screenAt()
  search.toggleFilter('mine')
  assert.deepEqual(search.domain(), [['ref', '=', 'me']])
  search.toggleFilter('late')
  search.toggleFilter('big')
  search.addWord({ f: 'partner_id', id: 7, l: 'Ada' })
  search.addWord({ f: 'partner_id', v: 'bob' })
  assert.deepEqual(search.domain(), ['|', ['ref', '=', 'me'], ['ref', '=', 'late'], ['ref', '=', 'big'], '|', ['partner_id', 'in', [7]], ['partner_id', 'ilike', 'bob']])
  assert.deepEqual(wordsOn(search).map(([kind]) => kind), ['words', 'filter', 'filter'])
  search.addWord({ f: 'partner_id', v: 'bob' }) // said already
  assert.equal(search.facets.value[0].words.length, 2)
  // A chip's cross takes all of its chip away, and nothing else.
  search.facets.value[1].drop()
  assert.deepEqual(search.domain(), [['ref', '=', 'big'], '|', ['partner_id', 'in', [7]], ['partner_id', 'ilike', 'bob']])
  search.facets.value[0].drop()
  search.facets.value[0].drop()
  assert.deepEqual(search.domain(), [])
  leave()
})

test('search: what is on stands in the address, and back shows the search before', async () => {
  const { search, loads, route, leave } = screenAt()
  search.toggleFilter('mine')
  const first = route.query
  search.addWord({ f: 'name', v: 'S1' })
  search.toggleGroup('by_customer')
  search.toggleGroup('field:day:month')
  const all = route.query
  const said = search.domain()
  await nextTurn()
  const before = loads.length
  Object.assign(route, { query: first, fullPath: '/a/5?back' })
  await nextTurn()
  assert.equal(loads.length, before + 1)
  assert.deepEqual(search.domain(), [['ref', '=', 'me']])
  assert.equal(search.groupings.value.length, 0)
  leave()
  // Copied to somebody else, the address is the whole search.
  const copied = screenAt(all)
  assert.deepEqual(copied.search.domain(), said)
  assert.deepEqual(copied.search.groupings.value.map((one) => [one.field, one.by]), [['partner_id', ''], ['day', 'month']])
  copied.leave()
})

test('search: an action starts with its filters, days, words and groupings, and stays without them once they are taken away', () => {
  const context = { search_default_by_day: 2, search_default_by_customer: 1, search_default_when: 'month', search_default_big: 1, search_default_late: 0, search_default_partner_id: 7, search_default_nothing: 1, default_name: 'x' }
  const { search, route, leave } = screenAt({}, { context })
  assert.deepEqual(wordsOn(search).map(([kind, label]) => [kind, label]), [['words', 'Customer'], ['filter', ''], ['date', 'Order Day'], ['group', '']])
  assert.deepEqual(search.groupings.value.map((one) => one.field), ['partner_id', 'day']) // by their numbers, not as they are written
  while (search.facets.value.length) {
    search.facets.value[0].drop()
  }
  assert.deepEqual(search.domain(), [])
  leave()
  const again = screenAt(route.query, { context })
  assert.equal(again.search.facets.value.length, 0)
  again.leave()
})

const KEPT = { id: 3, name: 'Big ones', domain: [['ref', '=', 'big']], groups: ['partner_id', 'day:week'], order: 'name desc', own: true, first: true, action: 5, broken: false }

test('search: one kept to start with stands in place of what the action starts with, and goes with all it brought', () => {
  const { search, leave } = screenAt({}, { context: { search_default_mine: 1 }, saved: [KEPT] })
  assert.deepEqual(wordsOn(search), [['star', '', ['Big ones']], ['group', '', ['Customer', 'Day: Week']]])
  assert.deepEqual(search.domain(), [['ref', '=', 'big']])
  assert.equal(search.view.order, 'name desc')
  assert.deepEqual(search.toKeep(), { domain: KEPT.domain, groups: KEPT.groups, order: KEPT.order })
  search.useSaved(KEPT)
  assert.deepEqual([search.facets.value.length, search.domain(), search.view.order], [0, [], ''])
  search.toggleFilter('late')
  search.useSaved(KEPT) // takes the place of what stood
  assert.deepEqual(search.domain(), [['ref', '=', 'big']])
  leave()
  // Only its own screen starts with it, and an address that says something of its own is that.
  const other = screenAt({}, { context: { search_default_mine: 1 }, saved: [{ ...KEPT, action: 6 }] })
  assert.deepEqual(other.search.domain(), [['ref', '=', 'me']])
  other.leave()
  const said = screenAt({ f: 'late' }, { saved: [KEPT] })
  assert.deepEqual(said.search.domain(), [['ref', '=', 'late']])
  said.leave()
  // The records behind a bar, or those a method found, are not narrowed by it.
  const opened = screenAt({ d: '[["id","in",[1,2]]]', dn: 'Found' }, { saved: [KEPT] })
  assert.deepEqual(opened.search.domain(), [['id', 'in', [1, 2]]])
  opened.leave()
  // Nor the list of a smart button, whose address says that the filters it would start with are taken away.
  const counted = screenAt({ d: '[["partner_id","=",7]]', dn: 'Orders', f: '-' }, { context: { search_default_mine: 1 }, saved: [KEPT] })
  assert.deepEqual([counted.search.domain(), counted.search.view.filters], [[['partner_id', '=', 7]], []])
  counted.leave()
})

test('search: a list groups at first as its view says, and stays without it once that is taken off, also when it is opened again', () => {
  const list = 'default_group_by="partner_id, day:week, gone"'
  const by = (screen) => screen.search.groupings.value.map((one) => [one.field, one.by])
  const first = screenAt({}, { list })
  assert.deepEqual(by(first), [['partner_id', ''], ['day', 'week']])
  first.search.toggleFilter('mine')
  assert.deepEqual([by(first).length, first.route.query.g], [2, undefined], 'the address says nothing of what the list does by itself')
  first.search.facets.value.find((one) => one.kind === 'group').drop()
  assert.deepEqual([by(first), first.route.query], [[], { f: 'mine', g: '-' }])
  first.leave()
  const { query } = first.route
  const again = screenAt(query, { list })
  assert.deepEqual([by(again), wordsOn(again.search).map(([kind]) => kind)], [[], ['filter']])
  again.search.toggleGroup('field:partner_id')
  assert.deepEqual(by(again), [['partner_id', '']])
  again.leave()
  // The other views of the action know nothing of it, neither that it is there nor that it was taken off.
  for (const said of [{}, query]) {
    const chart = screenAt(said, { list, kind: 'graph' })
    assert.deepEqual([by(chart), chart.search.view.group], [[], ''])
    chart.leave()
  }
  const turned = screenAt({}, { list })
  turned.search.switchTo('graph')
  assert.deepEqual(turned.route.query, { v: 'graph' })
  turned.leave()
})

test('search: a grouping the person chose is told to the other views, also where the list does the same by itself', () => {
  const list = 'default_group_by="partner_id"'
  const came = screenAt({ g: 'by_customer' }, { list }) // from a board that was grouped so, by the search's own entry for that field
  came.search.switchTo('graph')
  assert.deepEqual(came.route.query, { v: 'graph', g: 'by_customer' })
  came.leave()
  const chose = screenAt({ g: '-' }, { list })
  chose.search.toggleGroup('by_customer')
  assert.equal(chose.route.query.g, 'by_customer')
  chose.leave()
})

test('search: a grouping the action starts with, or a search kept to start with, stands in place of the list\'s own', () => {
  const list = 'default_group_by="partner_id"'
  const by = (options, query = {}) => {
    const { search, leave } = screenAt(query, { list, ...options })
    leave()
    return search.groupings.value.map((one) => one.field)
  }
  assert.deepEqual(by({ context: { search_default_by_day: 1 } }), ['day'])
  assert.deepEqual(by({ context: { search_default_mine: 1 } }), ['partner_id'])
  assert.deepEqual(by({ context: { search_default_mine: 1 } }, { f: '-' }), ['partner_id'])
  assert.deepEqual(by({ context: { search_default_mine: 1 } }, { g: '-' }), [])
  assert.deepEqual(by({ saved: [{ ...KEPT, groups: [] }] }), [], 'a kept search stands whole, and it has none')
  assert.deepEqual(by({ saved: [KEPT] }, { d: '[["id","in",[1,2]]]', dn: 'Found' }), ['partner_id'])
  const { search, leave } = screenAt({}, { list, saved: [KEPT] })
  search.useSaved(KEPT) // pressed again it is gone, and the list is as it is by itself
  assert.deepEqual(search.groupings.value.map((one) => one.field), ['partner_id'])
  leave()
})

test('search: a time is set beside the one before it, and a bar of either opens its own records', () => {
  const { search, went, leave } = screenAt()
  assert.equal(search.compared(), null)
  search.toggleDate('when', 'month')
  assert.equal(search.compared(), null)
  search.compareWith('previous')
  const { field, now, then } = search.compared()
  assert.equal(field, 'day')
  assert.equal(now.spans.length, 1)
  assert.equal(then.spans[0].stop, now.spans[0].start)
  assert.notDeepEqual(now.domain, then.domain)
  assert.deepEqual(now.domain, search.domain())
  search.openWithin([['ref', '=', 'a']], 'A')
  const own = went.at(-1).to.query
  assert.match(own.f, /when~month/u)
  search.openWithin([['ref', '=', 'a']], 'A', true)
  const before = went.at(-1).to.query
  assert.ok(!/when/u.test(before.f || ''))
  assert.equal(JSON.parse(before.d).filter((one) => one[0] === 'day').length, 2)
  search.compareWith('previous')
  assert.equal(search.compared(), null)
  leave()
})

test('search: a chart says with a chip what it is set beside, and a list, which cannot, says nothing', () => {
  const at = { f: 'when~month,when~year', j: 'year' }
  const { search, leave } = screenAt(at, { kind: 'graph' })
  const kinds = () => search.facets.value.map((facet) => facet.kind)
  assert.deepEqual(kinds(), ['date', 'compare'])
  assert.deepEqual(search.facets.value[1].words, [search.compared().then.label])
  assert.ok(search.canCompare && search.comparing.value)
  search.facets.value[1].drop()
  assert.deepEqual([kinds(), search.compared(), search.comparing.value], [['date'], null, false])
  leave()
  const listed = screenAt(at)
  assert.ok(!listed.search.canCompare && !listed.search.comparing.value)
  assert.deepEqual(listed.search.facets.value.map((facet) => facet.kind), ['date'])
  listed.leave()
})

test('search: a custom filter that is changed stands in place of the chip it was', () => {
  const { search, leave } = screenAt()
  search.toggleFilter('mine')
  search.addCustom({ domain: [['name', '=', 'a']], words: 'Name is a' })
  const [custom] = search.facets.value.filter((facet) => facet.kind === 'custom')
  search.addCustom({ domain: [['name', '=', 'b']], words: 'Name is b' }, custom.take)
  assert.deepEqual(search.domain(), [['ref', '=', 'me'], ['name', '=', 'b']])
  const [filter] = search.facets.value.filter((facet) => facet.kind === 'filter')
  search.addCustom({ domain: [['ref', '=', 'you']], words: 'Reference is you' }, filter.take)
  assert.deepEqual(search.domain(), [['name', '=', 'b'], ['ref', '=', 'you']])
  leave()
})

test('search: an address typed wrong or of a field that is gone searches for nothing by it', () => {
  const { search, leave } = screenAt({ s: '{"f"', g: 'field:gone,nothing', f: 'gone,when~never', cf: 'x', d: '{' })
  assert.deepEqual([search.domain(), search.groupings.value, search.facets.value.filter((one) => one.kind !== 'within')], [[], [], []])
  leave()
})

// ---- what is only typed (typing.js) ----------------------------------------------------------------------

const { PAUSE } = await import('../src/search/typing.js')
// Types a text and lets the pause go by, or `after` milliseconds of it.
async function typeIn(search, text, after = PAUSE) {
  search.typed.text = text
  await nextTurn()
  mock.timers.tick(after)
}
const withTimers = (work) => async () => {
  mock.timers.enable({ apis: ['setTimeout'] })
  try {
    await work()
  } finally {
    mock.timers.reset()
  }
}
const NAMED = (text) => ['|', ['name', 'ilike', text], ['ref', 'ilike', text]]

test('typing: a pause after the last letter asks what Enter would ask, once, and nothing of it is in the address', withTimers(async () => {
  const { search, loads, went, leave } = screenAt()
  await typeIn(search, 'a')
  assert.deepEqual(loads, [], 'one letter says too little')
  await typeIn(search, 'ad', PAUSE - 1)
  assert.deepEqual(loads, [])
  await typeIn(search, 'ada', PAUSE - 1)
  assert.deepEqual(loads, [], 'it waits anew after each letter')
  mock.timers.tick(1)
  assert.deepEqual(loads, [NAMED('ada')])
  await typeIn(search, ' ada ') // the same once more
  assert.equal(loads.length, 1)
  assert.deepEqual([went, search.facets.value, search.toKeep().domain], [[], [], []])
  search.keep('replace') // the list, scrolled, notes its place
  assert.deepEqual(went, [])
  search.addWord({ f: 'name', v: 'ada' }) // Enter: the same records, by a chip
  await nextTurn()
  mock.timers.tick(PAUSE)
  assert.deepEqual([loads.length, loads[1], search.typed.text, went.length], [2, NAMED('ada'), '', 1])
  leave()
}))

test('typing: a digit is enough, a single letter after others brings the list back, and so does an empty field', withTimers(async () => {
  const { search, loads, leave } = screenAt()
  await typeIn(search, '5')
  assert.deepEqual(loads.at(-1), NAMED('5'))
  await typeIn(search, 'ab')
  assert.deepEqual(loads.at(-1), NAMED('ab'))
  await typeIn(search, 'a')
  assert.deepEqual(loads.at(-1), [])
  await typeIn(search, 'ab')
  await typeIn(search, '', 0) // at once
  assert.deepEqual([loads.length, loads.at(-1)], [5, []])
  await typeIn(search, '   ')
  assert.equal(loads.length, 5)
  leave()
}))

test('typing: an emptied field brings the list back with its place, its order and its chips', withTimers(async () => {
  const { search, loads, route, leave } = screenAt({ f: 'mine', o: 'name desc', p: '160', a: '44' })
  await typeIn(search, 'ada')
  assert.deepEqual([search.view.offset, search.view.top, search.view.order], [0, 0, 'name desc'])
  assert.deepEqual(loads.at(-1), [['ref', '=', 'me'], ...NAMED('ada')])
  Object.assign(search.view, { offset: 30, top: 7 }) // scrolled in what was found
  search.keep('replace')
  assert.deepEqual([route.query.p, route.query.a], ['160', '44'])
  await typeIn(search, 'adam')
  await typeIn(search, '')
  assert.deepEqual([search.view.offset, search.view.top, search.view.order, loads.at(-1)], [160, 44, 'name desc', [['ref', '=', 'me']]])
  Object.assign(search.view, { offset: 240, top: 50 }) // gone on from there, and typed once more
  await typeIn(search, 'eve')
  await typeIn(search, '')
  assert.deepEqual([search.view.offset, search.view.top], [240, 50])
  leave()
}))

test('typing: a filter or an order chosen meanwhile stays, and the list then begins at its start', withTimers(async () => {
  const { search, loads, route, leave } = screenAt({ p: '160', x: '161-200' })
  await typeIn(search, 'ada')
  assert.equal(search.view.range, '')
  search.toggleFilter('mine')
  assert.deepEqual(loads.at(-1), [['ref', '=', 'me'], ...NAMED('ada')])
  search.orderBy('name')
  assert.deepEqual([route.query.o, route.query.f, route.query.p, route.query.x], ['name', 'mine', undefined, undefined])
  await typeIn(search, '')
  assert.deepEqual([search.view.offset, search.view.range, search.view.order, loads.at(-1)], [0, '', 'name', [['ref', '=', 'me']]])
  leave()
}))

test('typing: places a list shows come back too, and end with another search, filter or order', withTimers(async () => {
  const { search, leave } = screenAt({ x: '100-500', p: '99' })
  assert.equal(search.view.range, '100-500')
  await typeIn(search, 'ada')
  assert.equal(search.view.range, '')
  await typeIn(search, '')
  assert.deepEqual([search.view.range, search.view.offset], ['100-500', 99])
  const changes = [() => search.toggleFilter('late'), () => search.orderBy('name'), () => search.addWord({ f: 'name', v: 'x' }), () => search.toggleGroup('by_customer')]
  changes.forEach((change) => {
    Object.assign(search.view, { range: '100-500', offset: 99 })
    change()
    assert.deepEqual([search.view.range, search.view.offset], ['', 0])
  })
  leave()
}))

test('typing: nothing is asked while a row is typed in, and it is once that is done', withTimers(async () => {
  let isBusy = true
  const { search, loads, leave } = screenAt({}, { busy: () => isBusy })
  await typeIn(search, 'ada')
  mock.timers.tick(PAUSE * 3)
  assert.deepEqual(loads, [])
  isBusy = false
  mock.timers.tick(PAUSE)
  assert.deepEqual(loads, [NAMED('ada')])
  leave()
}))

test('typing: a held pause, another address, another view and a screen that is left ask nothing more', withTimers(async () => {
  const { search, loads, route, leave } = screenAt({ f: 'mine' })
  await typeIn(search, 'ada', 0)
  search.typing.hold()
  mock.timers.tick(PAUSE)
  assert.deepEqual(loads, [])
  await typeIn(search, 'adam')
  Object.assign(route, { query: { f: 'late', p: '80' }, fullPath: '/a/5?back' })
  await nextTurn()
  mock.timers.tick(PAUSE)
  assert.deepEqual([loads.length, loads.at(-1), search.typed.text, search.view.offset], [2, [['ref', '=', 'late']], '', 80])
  await typeIn(search, 'eve', 0)
  leave()
  mock.timers.tick(PAUSE)
  assert.equal(loads.length, 2)
  // A chart is not drawn anew for every letter.
  const chart = screenAt({}, { kind: 'graph' })
  globalThis.__overtaken = 0
  await typeIn(chart.search, 'ada')
  chart.search.toggleFilter('mine')
  assert.deepEqual([chart.loads, globalThis.__overtaken], [[[['ref', '=', 'me']]], 0])
  chart.leave()
}))
