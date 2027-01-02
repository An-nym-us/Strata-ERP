// Unit tests of what boards, filters and opened actions work out with no screen: conditions in
// Python with the names an action gives, days a condition names, groups of dates, a board's
// columns and bars, and the way back through an action opened from a record.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { dated, inGroup, relativeMoment } = await import('../src/shared/domain.js')
const { barOf, boardParts, columnsOf, keepBoard, keptBoard, placeAt, takeProgress } = await import('../src/boards/kanban.js')
const { faceOfValue, setFormats, valueOfFace } = await import('../src/server/moments.js')
const { evaluate, holds, written } = await import('../src/views/pyexpr.js')
const { markOf } = await import('../src/shared/states.js')
const { session } = await import('../src/server/api.js')
const { bindAction } = await import('../src/shared/store.js')
const { activeOf, cutTo, depthOfTrail, openedFor, trailOf, wayBack } = await import('../src/shared/trail.js')
const { searchParts } = await import('../src/views/views.js')
const { formatGroup, remaining, weekOf } = await import('../src/shared/words.js')
const { parseXml } = await import('../src/views/xml.js')

setFormats({ tz: 'America/Chicago' })

test('python: dictionaries, negative numbers and context.get', () => {
  assert.deepEqual(evaluate("{'default_project_id': active_id, 'n': -3,}", { active_id: 7 }), { default_project_id: 7, n: -3 })
  assert.deepEqual(evaluate('{}'), {})
  assert.equal(evaluate("context.get('a')", { context: { a: 5 } }), 5)
  assert.equal(evaluate("context.get('b')", { context: { a: 5 } }), null)
  assert.equal(evaluate("context.get('b', 9)", { context: { a: 5 } }), 9)
  assert.equal(holds("context.get('b')", { context: {} }), false)
  assert.throws(() => evaluate("{'a' 1}"))
  assert.throws(() => evaluate("{'a': 1 'b': 2}"))
  // Only what the values hold: nothing every object has is reached.
  assert.equal(evaluate('constructor', {}), null)
  assert.equal(evaluate('a.constructor', { a: {} }), null)
  assert.equal(evaluate("context.get('constructor')", { context: {} }), null)
})

test('python: a name an action does not give makes its text unreadable, not empty', () => {
  assert.deepEqual(written("[('user_id', '=', uid)]", { uid: 4 }, null), [['user_id', '=', 4]])
  assert.equal(written("[('user_id', '=', user.team)]", { uid: 4 }, null), null)
  assert.equal(written('', {}, 'nothing'), 'nothing')
  assert.equal(written('((', {}, 'nothing'), 'nothing')
})

test('the days a condition names are worked out on the clock of the person', () => {
  const now = Date.UTC(2026, 11, 12, 3, 30) // still the evening of the 11th in Chicago
  assert.equal(relativeMoment('today', 'date', now), '2026-12-11')
  assert.equal(relativeMoment('today', 'datetime', now), '2026-12-11 06:00:00')
  assert.equal(relativeMoment('now', 'datetime', now), '2026-12-12 03:30:00')
  assert.equal(relativeMoment('today +7d', 'date', now), '2026-12-18')
  assert.equal(relativeMoment('today -1w +1d', 'date', now), '2026-12-05')
  assert.equal(relativeMoment('today +1m', 'date', now), '2027-01-11')
  assert.equal(relativeMoment('today -1y', 'date', now), '2025-12-11')
  assert.equal(relativeMoment('now -2H +5M', 'datetime', now), '2026-12-12 01:35:00')
  assert.equal(relativeMoment('2026-12-11', 'date', now), null)
  assert.equal(relativeMoment('today or so', 'date', now), null)
  const fields = { day: { type: 'date' }, name: { type: 'char' } }
  assert.deepEqual(dated(['|', ['day', '<', 'today'], ['name', '=', 'today']], fields, now), ['|', ['day', '<', '2026-12-11'], ['name', '=', 'today']])
})

test('the records of one group, dates by the part they were grouped by', () => {
  assert.deepEqual(inGroup('stage_id', null), [['stage_id', '=', false]])
  assert.deepEqual(inGroup('stage_id', 4), [['stage_id', '=', 4]])
  assert.deepEqual(inGroup('day', '2026-12-01', 'month'), [['day', '>=', '2026-12-01'], ['day', '<', '2027-01-01']])
  assert.deepEqual(inGroup('day', '2026-10-01', 'quarter')[1], ['day', '<', '2027-01-01'])
  assert.deepEqual(inGroup('day', '2026-01-01', 'year')[1], ['day', '<', '2027-01-01'])
  assert.deepEqual(inGroup('day', '2026-12-28', 'week')[1], ['day', '<', '2027-01-04'])
  assert.deepEqual(inGroup('day', '2026-12-31', 'day')[1], ['day', '<', '2027-01-01'])
})

test('groups and days in words', () => {
  const day = { type: 'date' }
  assert.equal(formatGroup([3, 'Ada'], { type: 'many2one' }), 'Ada')
  assert.equal(formatGroup(null, day, 'month'), '')
  assert.equal(formatGroup('2026-12-01', day, 'month'), 'December 2026')
  assert.equal(formatGroup('2026-10-01', day, 'quarter'), 'Q4 2026')
  assert.equal(formatGroup('2026-12-28', day, 'week'), 'W53 2026')
  assert.equal(formatGroup('2026-01-01', day, 'year'), '2026')
  assert.equal(formatGroup('2026-12-11', day, 'day'), '12/11/2026')
  assert.equal(weekOf(new Date(Date.UTC(2027, 0, 1))), 53)
  assert.equal(weekOf(new Date(Date.UTC(2027, 0, 4))), 1)
  const now = Date.UTC(2026, 11, 12, 3, 30)
  assert.deepEqual(remaining('2026-12-11', now), { text: 'Today', late: false, soon: true })
  assert.equal(remaining('2026-12-12', now).text, 'Tomorrow')
  assert.deepEqual(remaining('2026-12-10', now), { text: 'Yesterday', late: true, soon: false })
  assert.equal(remaining('2026-12-14', now).text, 'In 3 days')
  assert.equal(remaining('2026-12-01', now).text, '10 days ago')
  assert.equal(remaining('2027-12-11', now).text, '12/11/2027')
  assert.equal(remaining('2026-12-12 05:59:59', now).text, 'Today') // one second before midnight in Chicago
  assert.equal(remaining(null, now).text, '')
})

test('a place on the clock and back, also over the night a clock is set', () => {
  assert.equal(valueOfFace(faceOfValue('2026-12-11 18:00:07'), 'datetime'), '2026-12-11 18:00:07')
  assert.equal(valueOfFace(faceOfValue('2026-12-11'), 'date'), '2026-12-11')
  // Moved a day later over the night of 8 March 2026 (23 hours long), the clock says the same.
  assert.equal(valueOfFace(faceOfValue('2026-03-07 18:00:00') + 86400000, 'datetime'), '2026-03-08 17:00:00')
})

const FIELDS = {
  name: { name: 'name', type: 'char', searchable: true, sortable: true },
  stage_id: { name: 'stage_id', type: 'many2one', model: 'stage' },
  state: { name: 'state', type: 'selection', selection: [{ value: 'a', label: 'In Progress' }, { value: 'z', label: 'Done' }] },
  color: { name: 'color', type: 'integer' },
  day: { name: 'day', type: 'date', searchable: true, sortable: true },
}

test('a board takes its parts from the view', () => {
  const parts = boardParts(
    parseXml(
      `<kanban default_group_by="stage_id" highlight_color="color" quick_create="false" type="action" action="12"><field name="gone"/><progressbar field="state" colors='{"z": "success"}'/>` +
        `<menu><a type="open">Open</a></menu><card><field name="name"/></card></kanban>`,
    ),
    FIELDS,
  )
  assert.deepEqual([parts.groupBy, parts.color, parts.opens, parts.quick, parts.newColumns, parts.draggable], ['stage_id', 'color', '12', false, true, true])
  assert.deepEqual(parts.fields.sort(), ['color', 'name', 'state']) // none the model has not got
  assert.deepEqual(parts.progress, { field: 'state', tones: [{ value: 'z', tone: 'success' }], sum: '' })
  assert.equal(parts.card.children[0].attrs.name, 'name')
  const bare = boardParts(parseXml('<kanban/>'), FIELDS)
  assert.equal(bare.card.children[0].attrs.name, 'name')
  assert.deepEqual([bare.progress, bare.menu, bare.color, bare.opens], [null, null, '', ''])
  assert.deepEqual(['', 'can_open="1"', 'can_open="0"', 'can_open="false"'].map((said) => boardParts(parseXml(`<kanban ${said}/>`), FIELDS).canOpen), [true, true, false, false])
})

test('a board has a column for every group, as it was left', () => {
  const got = { groups: [[null, 2], [[5, 'New'], 3], [[6, 'Done'], 0]], folded: [6] }
  const columns = columnsOf(got, FIELDS.stage_id, '', null)
  assert.deepEqual(columns.map((column) => [column.key, column.label, column.count, column.folded, column.asked]), [['', '', 2, false, 40], ['5', 'New', 3, false, 40], ['6', 'Done', 0, true, 40]])
  const kept = columnsOf(got, FIELDS.stage_id, '', { columns: { 5: { folded: true, only: 'z', shown: 120 }, 6: { folded: false } } })
  assert.deepEqual(kept.map((column) => [column.folded, column.only, column.asked]), [[false, '', 40], [true, 'z', 120], [false, '', 40]])
  // A choice field has a column for every choice, in the choices' order.
  const states = columnsOf({ groups: [['z', 4]] }, FIELDS.state, '', null)
  assert.deepEqual(states.map((column) => [column.value, column.label, column.count]), [['a', 'In Progress', 0], ['z', 'Done', 4]])
})

test('the bar of a column has a part for each state, and they fill it', () => {
  const columns = columnsOf({ groups: [[[5, 'New'], 4], [[6, 'Done'], 1]] }, FIELDS.stage_id, '', null)
  takeProgress(columns, [[[5, 'New'], 'a', 3], [[5, 'New'], 'z', 1], [[9, 'Gone'], 'z', 1]])
  const progress = { field: 'state', tones: [{ value: 'z', tone: 'success' }] }
  assert.deepEqual(barOf(columns[0], progress, FIELDS.state.selection), [
    { value: 'z', tone: 'success', label: 'Done', count: 1, share: 25 },
    { value: '', tone: 'plain', label: '', count: 3, share: 75 },
  ])
  assert.deepEqual(barOf(columns[1], progress), [])
})

test('a dropped card takes the place its height says', () => {
  assert.equal(placeAt([50, 150, 250], 10), 0)
  assert.equal(placeAt([50, 150, 250], 50), 1)
  assert.equal(placeAt([50, 150, 250], 200), 2)
  assert.equal(placeAt([50, 150, 250], 900), 3)
  assert.equal(placeAt([], 5), 0)
})

test('only the latest boards are kept for coming back', () => {
  keepBoard('first', { left: 1 })
  for (let at = 0; at < 30; at += 1) {
    keepBoard(`board ${at}`, { left: at })
  }
  assert.equal(keptBoard('first'), null)
  assert.deepEqual(keptBoard('board 0'), { left: 0 })
})

test('filters between separators are one set, and a date is grouped by a part of it', () => {
  const search = parseXml(
    `<search><filter name="mine" domain="[('name', '=', uid)]"/><filter name="none" domain="[('name', '=', False)]"/><separator/>` +
      `<filter name="late" domain="[('day', '&lt;', 'today')]"/><group><filter name="by_day" context="{'group_by': 'day:week'}" context-json='{"group_by": "day:week"}'/>` +
      `<filter name="by_month" context="{'group_by': 'day'}" context-json='{"group_by": "day"}'/></group></search>`,
  )
  const parts = searchParts(search, FIELDS, { uid: 2 })
  assert.deepEqual(parts.filters.map((filter) => [filter.name, filter.set, filter.domain]), [
    ['mine', 0, [['name', '=', 2]]],
    ['none', 0, [['name', '=', false]]],
    ['late', 1, [['day', '<', 'today']]],
  ])
  assert.deepEqual(parts.groups.map((group) => [group.field, group.by]), [['day', 'week'], ['day', 'month']])
  assert.deepEqual(searchParts(null, FIELDS), { textFields: [], fields: [], filters: [], dates: [], groups: [] })
})

test('an action opened for a record works out its conditions for it, and knows the way back', () => {
  const action = bindAction({ view_mode: ['kanban', 'map', 'list', 'form'], domain_text: "[('project_id', '=', active_id)]", context_text: "{'default_project_id': active_id}" }, 12)
  assert.deepEqual(action.domain, [['project_id', '=', 12]])
  assert.deepEqual(action.context, { default_project_id: 12 })
  assert.deepEqual(action.kinds, ['kanban', 'list'])
  session.user = { uid: 7 }
  assert.deepEqual(bindAction({ view_mode: ['list'], domain_text: "[('user_ids', 'in', uid)]" }, 0).domain, [['user_ids', 'in', 7]])
  session.user = null
  assert.deepEqual(bindAction({ view_mode: ['form'], domain: null, context: { a: 1 } }, 0).kinds, ['list'])

  const projects = trailOf({ name: 'action', params: { action: '6', trail: [] } })
  const to = openedFor(projects, 12, '9', { m: '3', q: 'ada' })
  assert.deepEqual(to, { name: 'action', params: { action: '6', trail: ['12', 't', '9'] }, query: { m: '3', b: 'q=ada' } })
  const tasks = trailOf(to)
  assert.deepEqual([tasks.action, tasks.record, activeOf(tasks.from), depthOfTrail(tasks)], [9, '', 12, 3])
  const task = trailOf({ name: 'action', params: { action: '6', trail: ['12', 't', '9', '44'] } })
  assert.deepEqual([task.action, task.record, task.from.action, depthOfTrail(task)], [9, 44, 6, 4])
  assert.deepEqual(wayBack(task, 3, { ...to.query, v: 'list' }).query, { m: '3', b: 'q=ada', v: 'list' })
  assert.deepEqual(wayBack(task, 1, to.query), { name: 'action', params: { action: '6', trail: [] }, query: { m: '3', q: 'ada' } })
  assert.deepEqual(wayBack(task, 2, to.query).params.trail, ['12'])
  assert.deepEqual(cutTo(task, 3).from, task.from)
  // From a link of a record: that linked record is what the action is for.
  assert.equal(activeOf(trailOf({ name: 'action', params: { action: '6', trail: ['12', 'm', 'res.partner', '7'] } })), 7)
  // What reads as no action is left off.
  assert.equal(trailOf({ name: 'action', params: { action: '6', trail: ['t', '9'] } }).action, 6)
  assert.equal(trailOf({ name: 'action', params: { action: '6', trail: ['new', 't', '9'] } }).action, 6)
})

test('a state is marked by what its value says', () => {
  assert.deepEqual(['1_done', '1_canceled', '03_approved', '02_changes_requested', '04_waiting_normal', '01_in_progress', null].map((value) => markOf(value).tone), ['success', 'danger', 'ready', 'warning', 'info', 'plain', 'plain'])
})

test('what a card of a shipped app puts at the end of its line stands there', () => {
  const styles = readFileSync(new URL('../src/boards/boards.css', import.meta.url), 'utf8')
  const project = readFileSync(new URL('../../apps/project/views/project_views.xml', import.meta.url), 'utf8')
  assert.match(project, /class="[^"]*\bms-auto\b/u)
  assert.match(styles, /\n\.card \.ms-auto \{\n {2}margin-left: auto;\n\}/u)
})
