// Unit tests of what a screen searches for (search.js): what it starts with, what stands as chips, what each press does to the
// conditions, and that the address says all of it, so that back, forward and a copied address find it again.
import assert from 'node:assert/strict'
import { test } from 'node:test'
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
  '../server/live.js': moduleOf('export const useLive = () => ({ ask: async () => ({}), begin() {}, follow() {} })'),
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
function screenAt(query = {}, { context = {}, saved = null, domain = [], kind = 'list' } = {}) {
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
  const screens = { fields, search: parseXml(SEARCH), list: parseXml('<list><field name="name"/><field name="day"/></list>') }
  const action = { id: 5, res_model: 'sale.order', kinds: ['list', 'graph'], domain, context, names: {} }
  let search = null
  const app = createApp({
    setup() {
      search = useSearch({ action, screens, trail: { action: 5, record: '', links: [], from: null }, kind })
      search.follow(() => loads.push(search.domain()))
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
