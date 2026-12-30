// Whatever shows records reads them again when somebody else saved one: every view, with the client's own search and following,
// before a server of pretence.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { reactive } from 'vue'
import { routeLocationKey, routerKey } from 'vue-router'

import { loadComponent } from './component.js'
import { opened } from './drawing.js'
import { passTurns, waitUntil } from './waiting.js'

const nothing = () => null
const listening = { addEventListener: nothing, removeEventListener: nothing }
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: nothing, setItem: nothing } })
Object.assign(globalThis, {
  ...listening,
  window: { ...listening, location: { hash: '#/a/1' }, innerWidth: 1200, matchMedia: () => ({ matches: false, ...listening }) },
  document: { ...listening, hidden: false, visibilityState: 'visible', documentElement: { classList: { add: nothing, remove: nothing } } },
  ResizeObserver: function ResizeObserver() {
    return { observe: nothing, unobserve: nothing, disconnect: nothing }
  },
  requestAnimationFrame: (run) => setImmediate(run),
  cancelAnimationFrame: nothing,
})
const { api, session } = await import('../src/server/api.js')
const { lookOnce } = await import('../src/server/live.js')
const { state } = await import('../src/shared/store.js')
const { parseXml } = await import('../src/views/xml.js')
session.user = { uid: 1, name: 'Ada', companies: [], settings: {} }

// What is asked and followed, each as "model/action"; a look says that all of it has gone from what the server remembers, so a
// screen that reads itself again has to ask anew.
let asked = []
beforeEach(() => {
  asked = []
  state.message = null
  api.model = async (model, action, body = {}) => {
    if (body.live) {
      asked.push(`${model}/${action}`)
    }
    return { records: [{ id: 7, res_id: { id: 7, name: 'Hall' }, activity_type_id: { id: 1 }, name: 'Hall', start: '2026-12-24', stop: '2026-12-25', stage: 'new' }], count: 1, groups: [], result: '{}', ...(body.live ? { live: 'a note' } : {}) }
  }
  api.live = async ({ questions }) => ({ wait: 1000, answers: questions.map(() => ({ gone: true })) })
  api.call = async () => '{"entries": [], "more": false}'
})

const field = (name, type, more = {}) => ({ name, label: name, type, searchable: true, sortable: true, ...more })
const fields = Object.fromEntries([field('name', 'char'), field('start', 'date'), field('stop', 'date'), field('amount', 'float'), field('stage', 'selection', { selection: [{ value: 'new', label: 'New' }] })].map((one) => [one.name, one]))
const arches = {
  list: '<list><field name="name"/></list>',
  kanban: '<kanban default_group_by="stage"><field name="name"/></kanban>',
  graph: '<graph><field name="stage"/><field name="amount" type="measure"/></graph>',
  pivot: '<pivot><field name="stage" type="row"/><field name="amount" type="measure"/></pivot>',
  calendar: '<calendar date_start="start"><field name="name"/></calendar>',
  gantt: '<gantt date_start="start" date_stop="stop"/>',
  activity: '<activity><field name="name"/></activity>',
}
// What the page of an action gives its view.
const screenOf = (kind) => reactive({
  action: { id: 1, name: 'Halls', res_model: 'hall', domain: [], context: {}, names: {}, kinds: [kind], view_mode: [kind], limit: 80 },
  screens: { fields, may: { create: true, write: true, unlink: true }, [kind]: parseXml(arches[kind]), search: parseXml('<search/>'), documents: [], printers: [] },
  trail: { action: 1, record: '', links: [], from: null },
  kind,
  crumbs: [],
})
const around = () => ({
  [routeLocationKey]: reactive({ name: 'action', query: {}, params: { action: '1', trail: '' }, path: '/a/1', fullPath: '/a/1' }),
  [routerKey]: { currentRoute: { value: { fullPath: '/a/1' } }, push: nothing, replace: nothing, resolve: () => ({ href: '' }) },
})

// Opens `file`, lets it read, says that somebody saved something, and gives what was asked before and after that.
async function followed(file, props, more = {}) {
  const given = { ...around(), ...more }
  const { got, close } = opened(await loadComponent(new URL(file, import.meta.url)), props, given)
  await passTurns(20)
  const before = [...asked]
  asked = []
  await lookOnce()
  await passTurns(20)
  const after = [...asked]
  const said = state.message
  return { got, before, after, said, close, route: given[routeLocationKey] }
}

for (const [kind, file] of Object.entries({ list: 'lists/ListView', kanban: 'boards/KanbanView', graph: 'charts/GraphView', pivot: 'charts/PivotView', calendar: 'calendar/CalendarView', gantt: 'calendar/GanttView', activity: 'chatter/ActivityView' })) {
  test(`the ${kind} view is read again when somebody else saved a record`, async (own) => {
    const { before, after, said, close } = await followed(`../src/${file}.vue`, screenOf(kind))
    own.after(close)
    assert.equal(said, null)
    assert.notDeepEqual(before, [])
    assert.deepEqual(after, before)
  })
}

test('a view is read again when the address says another search', async (own) => {
  const { before, close, route } = await followed('../src/calendar/GanttView.vue', screenOf('gantt'))
  own.after(close)
  asked = []
  Object.assign(route, { query: { q: 'hall' }, fullPath: '/a/1?q=hall' })
  await passTurns(20)
  assert.deepEqual(asked, before)
})

test("a record's messages and activities are read again when somebody else wrote one", async (own) => {
  const form = reactive({ model: 'hall', fields: { message_ids: {}, activity_ids: {} }, id: 7 })
  const { before, after, close } = await followed('../src/chatter/ChatterPanel.vue', {}, { form })
  own.after(close)
  assert.deepEqual(before.toSorted(), ['hall.activity/search', 'hall.message/search', 'hall/read'])
  assert.deepEqual(after.toSorted(), before.toSorted())
})

test('the bell looks again for what waits, and reads its open list with it', async (own) => {
  const lists = []
  api.call = async (model, ids, method) => {
    lists.push(method)
    return '{"entries": [], "more": false}'
  }
  const { got, before, after, close } = await followed('../src/chatter/BarNotices.vue', {})
  own.after(close)
  assert.deepEqual([before, after], [['mail.notification/call/inbox'], ['mail.notification/call/inbox']])
  const readings = () => lists.filter((method) => method === 'inbox').length
  assert.equal(readings(), 0, 'the list was not open')
  await got.read()
  assert.equal(readings(), 1)
  await lookOnce()
  await passTurns(20)
  assert.equal(readings(), 2)
})

test('a long list reads the rows that come into sight once it is scrolled and stands still', async (own) => {
  const ids = Array.from({ length: 500 }, (_, at) => at + 1)
  const wanted = []
  api.model = async (_model, action, body) => {
    const [[named, , these] = []] = body.domain || []
    if (named === 'id') {
      wanted.push(these)
    }
    const found = named === 'id' ? these : ids.slice(0, body.limit)
    return action === 'count' ? { count: ids.length } : { ids, records: found.map((id) => ({ id, name: `Hall ${id}` })), more: found.length < ids.length }
  }
  const { got, close } = await followed('../src/lists/ListView.vue', screenOf('list'))
  own.after(close)
  await waitUntil(() => got.long.value, 'the list to be long')
  wanted.length = 0
  got.frame.value = { clientHeight: 380, scrollHeight: 19000, scrollTop: 300 * 38, querySelectorAll: () => [], getBoundingClientRect: () => ({ top: 0 }) }
  got.look()
  await waitUntil(() => wanted.length > 0, 'the rows in sight to be read')
  assert.ok(wanted.flat().includes(301))
})
