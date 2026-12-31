// Unit tests of what every condition of a view may ask besides the record: who is signed in (uid), which day it is (today) and
// which moment (now), days named by a text ('today +7d'), and the same in the domain that says what a link offers, through the
// parts that draw the link. The clock stands still, at an evening on which UTC has the next day already.
import assert from 'node:assert/strict'
import { afterEach, beforeEach, mock, test } from 'node:test'
import { computed, h, reactive } from 'vue'
import { createApp, opened, partOf } from './drawing.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.window = { addEventListener() {}, removeEventListener() {} }
globalThis.location = { hash: '' }

const { evaluate, holds, written, writtenDomain } = await import('../src/views/pyexpr.js')
const beforeTheStore = [holds('uid', {}), written('uid', {}, 'refused')]
const { api, session } = await import('../src/server/api.js')
const { relativeMoment } = await import('../src/shared/domain.js')
const { bindAction } = await import('../src/shared/store.js')
const { setFormats } = await import('../src/server/moments.js')
const { parseXml } = await import('../src/views/xml.js')
const FieldWidget = await partOf('../src/fields/FieldWidget.vue')
const Many2oneField = await partOf('../src/fields/Many2oneField.vue')
const StageBar = await partOf('../src/fields/StageBar.vue')
const RecordPopover = await partOf('../src/calendar/RecordPopover.vue')

const EVENING = Date.UTC(2026, 11, 12, 3, 30) // half past nine on the 11th in Chicago

beforeEach(() => {
  mock.timers.enable({ apis: ['Date'], now: EVENING })
  setFormats({ tz: 'America/Chicago' })
  session.user = { uid: 5, name: 'Ada' }
})
afterEach(() => mock.timers.reset())

test('uid, today and now are known in every expression, and a field of that name goes before', () => {
  assert.deepEqual(['uid', 'today', 'now'].map((name) => evaluate(name, {})), [5, '2026-12-11', '2026-12-12 03:30:00'])
  assert.deepEqual(['uid', 'today', 'now'].map((name) => written(name, {}, 'refused')), [5, '2026-12-11', '2026-12-12 03:30:00'])
  const own = { uid: 9, today: 'Friday', now: null }
  assert.deepEqual(['uid', 'today', 'now'].map((name) => evaluate(name, own)), [9, 'Friday', null])
  assert.deepEqual(['uid', 'today', 'now'].map((name) => written(name, own, 'refused')), [9, 'Friday', null])
  assert.equal(holds('user_id == uid', { user_id: { id: 5, name: 'Ada' } }), true)
  assert.equal(holds('user_id == uid', { user_id: { id: 6, name: 'Bob' } }), false)
  assert.equal(holds('user_id == uid', { user_id: null }), false)
})

test('any other name is empty where a condition is asked and refused where a domain is read', () => {
  assert.equal(evaluate('tomorrow', {}), null)
  assert.equal(written('tomorrow', {}, 'refused'), 'refused')
  assert.equal(evaluate('today.day', {}), null)
  assert.equal(written('today.day', {}, 'refused'), 'refused')
  assert.equal(evaluate("today.get('day', 4)", {}), 4)
  assert.equal(evaluate('constructor', {}), null)
})

test('uid is told by the store, and is another when somebody else signs in', () => {
  assert.deepEqual(beforeTheStore, [false, 'refused'])
  const mine = reactive({ shown: computed(() => holds('user_id == uid', { user_id: 6 })) })
  assert.equal(mine.shown, false)
  session.user = { uid: 6, name: 'Bob' }
  assert.equal(mine.shown, true)
  const action = { view_mode: ['list'], domain_text: "[('user_id', '=', uid)]" }
  assert.deepEqual(bindAction(action, null).domain, [['user_id', '=', 6]])
  session.user = null
  assert.equal(evaluate('uid', {}), 0)
  assert.equal(bindAction(action, null).names.uid, 0)
})

// What each sign says of a value before another, of the same one, and of one after it; and the sign that says so the other way round.
const SIGNS = {
  '<': [[true, false, false], '>'],
  '<=': [[true, true, false], '>='],
  '==': [[false, true, false], '=='],
  '!=': [[true, false, true], '!='],
  '>=': [[false, true, true], '<='],
  '>': [[false, false, true], '<'],
}

test('the card beside a bar asks a field called uid before who is signed in', () => {
  const fields = { note: { name: 'note', label: 'Note', type: 'char' }, uid: { name: 'uid', label: 'Its user', type: 'integer' } }
  const said = (condition, record) => {
    const node = parseXml(`<field name="note" invisible="${condition}"/>`)
    const times = { data: { open: { event: { id: 1, record } } }, parts: { fields: [node] }, fields, search: { action: { names: { context: {}, uid: 5 } } } }
    const { got, close } = opened(RecordPopover, { times })
    const names = got.lines.value.map((line) => line.name)
    close()
    return names
  }
  assert.deepEqual([said('uid == 9', { note: 'x', uid: 9 }), said('uid == 5', { note: 'x', uid: 9 }), said('uid == 5', { note: 'x' })], [[], ['note'], []])
})

// Holds every sign, both ways round, to what it says of `values`: one before `word`, the one it names, and one after it.
function holdsTo(word, values) {
  for (const [sign, [expected, mirrored]] of Object.entries(SIGNS)) {
    assert.deepEqual(values.map((at) => evaluate(`at ${sign} ${word}`, { at })), expected, `at ${sign} ${word}`)
    assert.deepEqual(values.map((at) => evaluate(`${word} ${mirrored} at`, { at })), expected, `${word} ${mirrored} at`)
  }
}

test('a day is compared with the day a word or a text names', () => {
  holdsTo('today', ['2026-12-10', '2026-12-11', '2026-12-12'])
  holdsTo("'today'", ['2026-12-10', '2026-12-11', '2026-12-12'])
  holdsTo("'today +7d'", ['2026-12-17', '2026-12-18', '2026-12-19'])
  holdsTo("'now -22H'", ['2026-12-09', '2026-12-10', '2026-12-11'])
})

test('a moment is compared with the moment a word or a text names, and a day begins on the clock of the person', () => {
  holdsTo('now', ['2026-12-12 03:29:59', '2026-12-12 03:30:00', '2026-12-12 03:30:01'])
  holdsTo("'now'", ['2026-12-12 03:29:59', '2026-12-12 03:30:00', '2026-12-12 03:30:00.250000'])
  holdsTo("'now -2H'", ['2026-12-12 01:29:59', '2026-12-12 01:30:00', '2026-12-12 01:30:01'])
  holdsTo('today', ['2026-12-11 05:59:59', '2026-12-11 06:00:00', '2026-12-11 06:00:01'])
  holdsTo("'today'", ['2026-12-11 05:59:59', '2026-12-11 06:00:00', '2026-12-11 06:00:01'])
  assert.equal(evaluate('day < at', { day: '2026-12-12', at: '2026-12-12 05:00:00' }), false, 'it is still the 11th there')
})

test('an empty day is neither before nor after, and is no day', () => {
  for (const word of ['today', "'today'", "'today +7d'", 'now', "'now'"]) {
    for (const sign of Object.keys(SIGNS)) {
      assert.equal(evaluate(`at ${sign} ${word}`, { at: null }), sign === '!=', `at ${sign} ${word}`)
      assert.equal(evaluate(`${word} ${sign} at`, { at: null }), sign === '!=', `${word} ${sign} at`)
    }
  }
  assert.equal(holds("not (at < 'today')", { at: null }), true)
})

test('beside anything but a day or a moment a text is the text it is', () => {
  assert.equal(evaluate("name == 'today'", { name: 'today' }), true)
  assert.equal(evaluate("name == 'today'", { name: '11 December' }), false)
  assert.equal(evaluate("name == 'today'", { name: '2026-12-11 or so' }), false)
  assert.equal(evaluate("name < 'today'", { name: 'Ada' }), true)
  assert.equal(evaluate("name < 'today'", { name: 'due 2026-12-11' }), true)
  assert.equal(evaluate("name < 'today'", { name: 'due 2026-12-12 03:30:00' }), true)
  assert.equal(evaluate("name < 'today'", { name: '2026-12-12 or so' }), true)
  assert.equal(evaluate("name < 'today'", { name: '2026-12-12 03:30:00 or so' }), true)
  assert.equal(evaluate("days < 'today'", { days: ['2026-12-12'] }), true)
  assert.equal(evaluate("amount < 'today'", { amount: 3 }), false)
  assert.equal(evaluate("day == 'today or so'", { day: '2026-12-11' }), false)
  assert.equal(evaluate("['today'] == day", { day: '2026-12-11' }), false)
  assert.equal(evaluate("day in ('today', 'now')", { day: '2026-12-11' }), false)
  assert.equal(evaluate('day in (today, now)', { day: '2026-12-11' }), true)
})

test('and, or and not go on from what a comparison with a day says', () => {
  const late = { day: '2026-12-01', state: 'open', user_id: 5 }
  assert.equal(holds("not (day < 'today')", late), false)
  assert.equal(holds("day < 'today' and state not in ('done', 'cancel') and user_id == uid", late), true)
  assert.equal(holds("day < 'today' and state not in ('done', 'cancel')", { ...late, state: 'done' }), false)
  assert.equal(holds("day > 'today' or state == 'open'", late), true)
  assert.equal(holds("day > 'today' or state == 'done'", late), false)
})

test('steps go over the end of a month and stay within the years a day is written with', () => {
  mock.timers.setTime(Date.UTC(2027, 0, 31, 18))
  assert.equal(evaluate("day == 'today +1d'", { day: '2027-02-01' }), true)
  assert.equal(evaluate("day == 'today +1m'", { day: '2027-02-28' }), true)
  assert.equal(evaluate("day == 'today =1d -1d'", { day: '2026-12-31' }), true)
  assert.deepEqual(['today +7972y', 'today +7973y', 'today -1027y', 'today -1028y', 'today +99999999999999d'].map((text) => relativeMoment(text, 'date')), ['9999-01-31', null, '1000-01-31', null, null])
})

test('the day is the one where the person is', () => {
  setFormats({ tz: 'Asia/Tokyo' })
  assert.equal(evaluate('today', {}), '2026-12-12')
  assert.equal(evaluate("day == 'today'", { day: '2026-12-12' }), true)
  assert.equal(evaluate("at == 'today'", { at: '2026-12-11 15:00:00' }), true)
  setFormats({ tz: 'America/Chicago' })
  mock.timers.setTime(Date.UTC(2026, 11, 12, 6))
  assert.equal(evaluate("day == 'today'", { day: '2026-12-12' }), true, 'midnight has come in Chicago')
})

test('now is exact also in the hour the clock on the wall shows twice', () => {
  mock.timers.setTime(Date.UTC(2027, 10, 7, 7, 30)) // half past one for the second time
  assert.equal(evaluate('now', {}), '2027-11-07 07:30:00')
  assert.equal(evaluate("at < 'now'", { at: '2027-11-07 07:00:00' }), true)
  assert.equal(evaluate("day == 'now'", { day: '2027-11-07' }), true)
})

// ---- what a link offers ------------------------------------------------------------------

const everyNode = (node) => [node, ...(node.children || []).flatMap(everyNode)]

// What the server is asked for when somebody goes into the link `attrs` describe, on a form with these `values`.
async function askedBy(attrs, values = {}, field = {}, more = {}) {
  const asked = []
  api.model = async (model, action, body) => {
    asked.push({ model, action, domain: body.domain })
    return { result: [], records: [] }
  }
  const fields = { project_id: { name: 'project_id', label: 'Project', type: 'many2one', model: 'project', ...field } }
  const form = reactive({ model: 'task', id: 1, fields, values: { project_id: null, ...values }, locked: false, busy: false, setValue() {}, commit() {}, ...more })
  const node = parseXml('<field name="project_id"/>')
  Object.assign(node.attrs, attrs)
  const root = {}
  const app = createApp({ name: 'PageAbove', render: () => h(FieldWidget, { node }) })
  Object.entries({ Many2oneField, StageBar }).forEach(([name, part]) => app.component(name, part))
  app.provide('form', form)
  app.mount(root)
  everyNode(root).filter((one) => one.tag === 'input').forEach((box) => box.given.onFocus())
  await waitUntil(() => asked.some((one) => one.action === 'name_search'))
  app.unmount()
  return asked.find((one) => one.action === 'name_search').domain
}

for (const [part, look] of [['a box to find a record in', {}], ['a bar of steps', { widget: 'statusbar' }]]) {
  test(`${part} offers what is of the person and of the day`, async () => {
    const offered = (domain, values) => askedBy({ ...look, domain }, values)
    assert.deepEqual(await offered("[('user_id', '=', uid)]"), [['user_id', '=', 5]])
    assert.deepEqual(await offered("[('user_id', '=', uid)]", { uid: 9 }), [['user_id', '=', 9]])
    assert.deepEqual(await offered("[('date_end', '>=', today)]"), [['date_end', '>=', '2026-12-11']])
    assert.deepEqual(await offered("[('date_end', '>=', 'today -7d')]"), [['date_end', '>=', '2026-12-04']])
    assert.deepEqual(await offered("['|', ('date_end', '=', False), ('date_end', '<', 'now +3H')]"), ['|', ['date_end', '=', false], ['date_end', '<', '2026-12-12']])
    assert.deepEqual(await offered("[('name', 'ilike', 'today'), ('name', '=', 'Ada')]"), [['name', 'ilike', 'today'], ['name', '=', 'Ada']])
    assert.deepEqual(await offered("[('team_id', '=', nobody)]"), [])
    assert.deepEqual(await offered('allowed', { allowed: null }), [], 'a field that is empty says nothing')
    assert.deepEqual(await askedBy(look, {}, { domain: "[('user_id', '=', uid)]" }), [['user_id', '=', 5]], 'what the model says')
  })
}

test('a link in a line may ask for what the record says that the line is of', async () => {
  const domain = "[('partner_id', '=', parent.partner_id)]"
  assert.deepEqual(await askedBy({ domain }, {}, {}, { parent: { values: { partner_id: { id: 4, name: 'Mill' } } } }), [['partner_id', '=', 4]])
})

test('a text names a day in the domain of a link where it is compared, and only in a whole condition', () => {
  const said = (domain) => writtenDomain(domain, {})
  for (const sign of ['=', '!=', '<', '<=', '>', '>=']) {
    assert.deepEqual(said(`[('day', '${sign}', 'today')]`), [['day', sign, '2026-12-11']])
  }
  assert.deepEqual(said("[('day', 'in', ['today'])]"), [['day', 'in', ['today']]])
  assert.deepEqual(said("[None, ('day', '=', 'today', 1)]"), [null, ['day', '=', 'today', 1]])
  assert.deepEqual(said("'some text'"), 'some text', 'what is no list is left for the server to refuse')
  assert.deepEqual(said(''), [])
})
