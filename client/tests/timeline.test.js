// Calendars and Gantt charts with no browser: the time they show, where records lie in it, what a
// drag writes, and what must move along when something others wait for is moved.
import assert from 'node:assert/strict'
import { test } from 'node:test'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
const { setFormats } = await import('../src/server/moments.js')
const {
  DAY, dayOfTimes, divisions, faceFrom, firstWeekday, ganttRows, HOUR, inWindow, MINUTE, namedEvery, packLanes, perDay, placeFrom, placeText, pushedBy, rowOf, SCALES, scrolledTo, snapAt, snapped, spanText, stepped, timeParts, timesOf, tintFor, valuesAt, windowName, windowOf,
} = await import('../src/calendar/timeline.js')
const { parseXml } = await import('../src/views/xml.js')
const { listQuery, listState, newWith, startsWith, wayBack, trailOf } = await import('../src/shared/trail.js')

const face = (text) => Date.parse(`${text.length > 10 ? text : `${text}T00:00:00`}Z`)
const day = (number) => new Date(number).toISOString().slice(0, 16)
setFormats({ tz: 'America/Chicago', date_format: 'iso', time_format: '24' })

const type = (name, kind, more = {}) => [name, { name, type: kind, label: name, searchable: true, sortable: true, ...more }]
const fields = Object.fromEntries([type('name', 'char'), type('from', 'datetime'), type('to', 'datetime'), type('first', 'date'), type('last', 'date'), type('hours', 'float'), type('all', 'boolean'), type('color', 'integer'), type('who', 'many2one', { model: 'x' }), type('kind', 'selection', { selection: [{ value: 'a' }, { value: 'b' }] }), type('before', 'many2many', { model: 'm' })])
const partsOf = (xml) => timeParts(parseXml(xml), fields)

test('windows: what each scale shows, and the next and the one before', () => {
  const at = face('2026-12-11T15:42:10')
  const shown = (scale, first) => Object.values(windowOf(scale, at, first)).map(day)
  assert.deepEqual(shown('year'), ['2026-01-01T00:00', '2027-01-01T00:00'])
  assert.deepEqual(shown('quarter'), ['2026-10-01T00:00', '2027-01-01T00:00'])
  assert.deepEqual(shown('month'), ['2026-12-01T00:00', '2027-01-01T00:00'])
  assert.deepEqual(shown('week', 1), ['2026-12-07T00:00', '2026-12-14T00:00'])
  assert.deepEqual(shown('week', 0), ['2026-12-06T00:00', '2026-12-13T00:00'])
  assert.deepEqual(shown('day'), ['2026-12-11T00:00', '2026-12-12T00:00'])
  assert.deepEqual(shown('hour'), ['2026-12-11T15:00', '2026-12-11T16:00'])
  assert.equal(day(stepped('month', face('2026-01-31'), 1)), '2026-02-28T00:00')
  assert.equal(day(stepped('year', face('2024-02-29'), -1)), '2023-02-28T00:00')
  assert.equal(day(stepped('hour', at, -16)), '2026-12-10T23:42')
  assert.equal(firstWeekday('de-DE') === 1 && [0, 1].includes(firstWeekday('en-US')), true)
  assert.equal(firstWeekday('!'), 1)
  for (const scale of SCALES) {
    const window = windowOf(scale, at)
    assert.ok(windowName(scale, window).length > 3)
    // A step forward shows what comes right after.
    assert.equal(windowOf(scale, stepped(scale, window.start, 1)).start, window.stop, scale)
  }
})

test('divisions: they fill the window without a gap', () => {
  for (const scale of SCALES) {
    for (const first of [0, 1, 6]) {
      const window = windowOf(scale, face('2026-02-11T15:00:00'), first)
      const { heads, cells } = divisions(scale, window, first)
      for (const line of [heads, cells]) {
        assert.equal(line[0].start, window.start, scale)
        assert.equal(line[line.length - 1].stop, window.stop, scale)
        line.slice(1).forEach((part, index) => assert.equal(part.start, line[index].stop))
        assert.ok(line.every((part) => part.label))
      }
    }
  }
  const month = divisions('month', windowOf('month', face('2026-12-11')), 1)
  assert.equal(month.cells.length, 31)
  assert.deepEqual(month.cells.filter((cell) => cell.off).map((cell) => cell.label).slice(0, 3), ['5', '6', '12'])
  assert.deepEqual(month.heads.map((head) => head.label), ['W49', 'W50', 'W51', 'W52', 'W53'])
  assert.equal(divisions('hour', windowOf('hour', face('2026-12-11T15:00:00'))).cells.length, 12)
})

test('a chart wider than the screen opens with now in the middle of what is in sight, another time at its beginning', () => {
  assert.equal(scrolledTo(400, 300), 250)
  assert.equal(scrolledTo(151, 300), 1)
  assert.equal(scrolledTo(149, 300), 0) // never before its beginning
  assert.equal(scrolledTo(null, 300), 0)
})

test('divisions: on a narrow screen so many columns stay unnamed that every name has room', () => {
  const cells = Array.from({ length: 28 }, () => ({ label: '12 AM' })) // a week in quarters of days: 35 pixels each name
  assert.equal(namedEvery(cells, 28 * 35), 1)
  assert.equal(namedEvery(cells, (28 * 35) - 1), 2)
  assert.equal(namedEvery(cells, 28 * 20), 2)
  assert.equal(namedEvery(cells, 28 * 7), 6) // five would name other hours each day
  assert.equal(namedEvery(cells, 28), 12)
})

test('places in an address: a day, or a day with its hour', () => {
  assert.equal(placeText(face('2026-12-11')), '2026-12-11')
  assert.equal(placeText(face('2026-12-11T14:20:00')), '2026-12-11T14')
  assert.equal(placeFrom('2026-12-11T14'), face('2026-12-11T14:00:00'))
  assert.equal(placeFrom('2026-13-41'), null)
  assert.equal(placeFrom('x'), null)
  const shown = { ...listState({}), at: '2026-12-11', scale: 'week', tint: 'who', rows: '-' }
  assert.deepEqual(listState(listQuery({ m: '1' }, shown)), shown)
})

test('a new record starts with what was pressed, and the list it goes back to knows nothing of it', () => {
  const trail = trailOf({ name: 'action', params: { action: '9', trail: [] } })
  const to = newWith(trail, { who: 3, first: '2026-12-11' }, { m: '1', v: 'calendar' })
  assert.deepEqual(startsWith(to.query), { who: 3, first: '2026-12-11' })
  for (const wrong of [{}, { n: '[1]' }, { n: '{' }, { n: '3' }, { n: 'null' }]) {
    assert.deepEqual(startsWith(wrong), {})
  }
  assert.deepEqual(wayBack({ ...trail, record: 'new' }, 1, to.query).query, { m: '1', v: 'calendar' })
})

test('view: what it says, and no field the model has not', () => {
  const parts = partsOf('<gantt date_start="from" date_stop="to" color="who" default_group_by="kind,who" default_scale="week" scales="day, week,decade" dependency_field="before" dependency_inverted_field="constructor" quick_create="0"><field name="kind"/><field name="nothing"/></gantt>')
  assert.deepEqual([parts.start, parts.stop, parts.tint, parts.rows, parts.before, parts.after, parts.scale, parts.scales, parts.quick, parts.type], ['from', 'to', 'who', 'kind', 'before', '', 'week', ['day', 'week'], false, 'datetime'])
  assert.deepEqual(parts.names, ['name', 'from', 'to', 'who', 'kind', 'before'])
})

test('a drag moves by the step the view names for a scale, and by the chart\'s own at the others', () => {
  const steps = (said) => {
    const parts = partsOf(`<gantt date_start="from" ${said}/>`)
    return ['day', 'week', 'month', 'year'].map((scale) => snapAt(parts, scale) / MINUTE)
  }
  assert.deepEqual(steps(''), [15, 60, 1440, 1440])
  assert.deepEqual(steps(`precision="{'day': 'hour:half', 'week': 'day:half', 'month': 'day'}"`), [30, 720, 1440, 1440])
  assert.deepEqual(steps(`precision="{'day': 'hour', 'month': 'day:half'}"`), [60, 60, 720, 1440])
  assert.deepEqual(steps(`precision="{'day': 'hour:quarter', 'week': 'day'}"`), [15, 1440, 1440, 1440])
  assert.deepEqual(steps(`precision="{'day': 'hour:full', 'week': 'day:full'}"`), [60, 1440, 1440, 1440])
})

test('times: of moments, of days, with a length, with only one end; and what a drag writes back', () => {
  const moments = partsOf('<calendar date_start="from" date_stop="to"/>')
  const record = { from: '2026-12-11 15:00:00', to: '2026-12-12 06:00:00' } // 9:00 to midnight in Chicago
  const times = timesOf(record, moments)
  assert.deepEqual([day(times.start), day(times.stop), times.whole], ['2026-12-11T09:00', '2026-12-12T00:00', false])
  assert.deepEqual(valuesAt(moments, times, record), record)
  assert.deepEqual(valuesAt(moments, { ...times, start: times.start + DAY, stop: times.stop + DAY }, record), { from: '2026-12-12 15:00:00', to: '2026-12-13 06:00:00' })
  // Across the night the clocks go back, the wall clock keeps its reading.
  const late = timesOf({ from: '2026-10-31 14:00:00', to: '2026-10-31 15:00:00' }, moments)
  assert.deepEqual(valuesAt(moments, { ...late, start: late.start + DAY, stop: late.stop + DAY }), { from: '2026-11-01 15:00:00', to: '2026-11-01 16:00:00' })

  const days = partsOf('<calendar date_start="first" date_stop="last"/>')
  const trip = { first: '2026-12-11', last: '2026-12-13' }
  assert.deepEqual([timesOf(trip, days).stop - timesOf(trip, days).start, timesOf(trip, days).whole], [3 * DAY, true])
  assert.deepEqual(valuesAt(days, timesOf(trip, days), trip), trip)

  const long = partsOf('<calendar date_start="from" date_delay="hours" all_day="all"/>')
  const call = { from: '2026-12-11 15:00:00', hours: 1.5, all: false }
  assert.equal(timesOf(call, long).stop - timesOf(call, long).start, 1.5 * HOUR)
  assert.deepEqual(valuesAt(long, { ...timesOf(call, long), stop: timesOf(call, long).start + (2 * HOUR) }, call), { from: '2026-12-11 15:00:00', hours: 2 })
  assert.equal(timesOf({ ...call, all: true }, long).whole, true)
  assert.equal(valuesAt(long, { start: 0, stop: DAY, whole: true }).all, true)

  // Only an end: it stands at that, and a drag does not give it a beginning.
  const due = { from: null, to: '2026-12-11 23:00:00' }
  assert.equal(day(timesOf(due, moments).stop), '2026-12-11T17:00')
  assert.equal(timesOf(due, moments, false), null)
  assert.deepEqual(Object.keys(valuesAt(moments, timesOf(due, moments), due)), ['to'])
  assert.equal(timesOf({ from: null, to: null }, moments), null)
  assert.equal(spanText(times), '2026-12-11 09:00 – 2026-12-12 00:00')
  assert.equal(spanText(timesOf(trip, days)), '2026-12-11 – 2026-12-13')
})

test('what is asked for: records that lie in the window in part', () => {
  const moments = partsOf('<calendar date_start="from" date_stop="to"/>')
  const window = windowOf('day', face('2026-12-11'))
  assert.deepEqual(inWindow(moments, window, false), [['from', '<', '2026-12-12 06:00:00'], ['to', '>=', '2026-12-11 06:00:00']])
  const whole = inWindow(moments, window)
  assert.equal(whole.filter((item) => item === '|').length, 2)
  assert.deepEqual(inWindow(partsOf('<calendar date_start="first"/>'), window), [['first', '>=', '2026-12-11'], ['first', '<', '2026-12-12']])
})

test('lanes: no bar lies on another, and no more lanes than overlap', () => {
  const bars = Array.from({ length: 200 }, (_, at) => ({ start: (at * 37) % 101, stop: ((at * 37) % 101) + 1 + ((at * 13) % 9) }))
  const lanes = packLanes(bars)
  for (const one of bars) {
    assert.ok(bars.every((other) => other === one || other.lane !== one.lane || other.stop <= one.start || other.start >= one.stop))
  }
  const deepest = Math.max(...Array.from({ length: 110 }, (_, at) => bars.filter((bar) => bar.start <= at && at < bar.stop).length))
  assert.equal(lanes, deepest)
})

test('a week of a month: every record is drawn or counted as hidden on each of its days', () => {
  const start = face('2026-12-07')
  const events = Array.from({ length: 30 }, (_, at) => ({ id: at, start: start + ((((at * 5) % 9) - 1) * DAY) + (9 * HOUR), stop: start + ((((at * 5) % 9) - 1 + (at % 4)) * DAY) + (12 * HOUR) }))
  for (const most of [1, 2, 3, 50]) {
    const { bars, hidden } = rowOf(events, start, 7, most)
    for (let index = 0; index < 7; index += 1) {
      const there = events.filter((event) => event.start < start + ((index + 1) * DAY) && event.stop > start + (index * DAY)).length
      const drawn = bars.filter((bar) => bar.from <= index && index < bar.from + bar.span)
      assert.equal(drawn.length + hidden[index], there, `${most} ${index}`)
      assert.ok(drawn.length + (hidden[index] ? 1 : 0) <= most)
    }
  }
  const [alone] = rowOf([{ id: 1, start, stop: start + DAY }], start, 7, 3).bars
  assert.deepEqual([alone.from, alone.span, alone.begins, alone.ends], [0, 1, true, true]) // until midnight is not the day after
})

test('a day of hours: what overlaps is side by side', () => {
  const start = face('2026-12-11')
  const at = (from, to) => ({ start: start + (from * HOUR), stop: start + (to * HOUR) })
  const blocks = dayOfTimes([at(9, 11), at(10, 12), at(11, 13), at(14, 15), at(16, 16), at(-5, 1), at(23, 30), at(30, 31)], start, 30 * MINUTE)
  assert.deepEqual(blocks.map((block) => [block.column, block.columns]), [[0, 1], [0, 2], [1, 2], [0, 2], [0, 1], [0, 1], [0, 1]])
  assert.equal(blocks[0].begins, false)
  assert.equal(blocks[6].ends, false)
  assert.equal(blocks[5].height, 0.5 / 24) // one of no length can still be seen
  assert.ok(blocks.every((block) => block.top >= 0 && block.top + block.height <= 1))
})

test('a Gantt chart: rows as high as their lanes, bars where their times are', () => {
  const window = windowOf('day', face('2026-12-11'))
  const at = (id, from, to, rows) => ({ id, rows, start: window.start + (from * HOUR), stop: window.start + (to * HOUR) })
  const events = [at(1, 0, 12, ['a']), at(2, 6, 18, ['a', 'b']), at(3, -6, 3, ['b']), at(4, 23, 23, ['b'])]
  const rows = ganttRows(events, window, 2400, (event) => event.rows.map((key) => ({ key, label: key })), { lane: 10, pad: 2, least: 5 })
  assert.deepEqual(rows.map((row) => [row.key, row.lanes, row.top, row.height]), [['a', 2, 0, 24], ['b', 1, 24, 14]])
  assert.deepEqual(rows[0].bars.map((bar) => [bar.left, bar.width]), [[0, 1200], [600, 1200]])
  assert.deepEqual([rows[1].bars[1].left, rows[1].bars[1].width, rows[1].bars[1].begins], [0, 300, false])
  assert.equal(rows[1].bars[2].width, 5)
  assert.equal(snapped(37 * MINUTE, 15 * MINUTE), 30 * MINUTE)
})

test('links: what waits moves as far as it must, and what waits for that', () => {
  const node = (start, stop, next = []) => ({ start, stop, next })
  const nodes = new Map([[1, node(5, 10, [2, 3, 4])], [2, node(8, 9, [5])], [3, node(10, 11)], [4, node(null, null, [5])], [5, node(9, 12, [6])], [6, node(20, 21)]])
  assert.deepEqual(pushedBy(nodes, 1), [{ id: 2, start: 10, stop: 11 }, { id: 5, start: 11, stop: 14 }])
  // Two ways to the same one: the later counts.
  const two = new Map([[1, node(0, 5, [2, 3])], [2, node(1, 2, [4])], [3, node(1, 9, [4])], [4, node(0, 1)]])
  assert.deepEqual(pushedBy(two, 1).find((one) => one.id === 4), { id: 4, start: 13, stop: 14 })
  assert.deepEqual(pushedBy(new Map([[1, node(0, 5, [1])]]), 1), [])
})

test('numbers of each day, from the server or counted', () => {
  const window = windowOf('week', face('2026-12-11'))
  const counted = perDay([{ start: face('2026-12-08T22:00:00'), stop: face('2026-12-10T02:00:00') }, { start: face('2026-12-09'), stop: face('2026-12-09') }, { start: face('2026-12-01'), stop: face('2026-12-08') }], window)
  assert.deepEqual([...counted].map(([at, count]) => [day(at).slice(8, 10), count]).sort(), [['07', 1], ['08', 1], ['09', 2], ['10', 1]])
  assert.deepEqual([...perDay([], window, [['2026-12-09 00:00:00', 7], [null, 3]])], [[face('2026-12-09'), 7]])
  assert.equal(faceFrom('2026-12-09 14:00:00'), face('2026-12-09T14:00:00'))
})

test('colours: a number its own, a choice its place, a link the colour it was given or one of its own', () => {
  const none = () => 0
  assert.equal(tintFor(13, fields.color, none), 1)
  assert.equal(tintFor('b', fields.kind, none), 2)
  assert.equal(tintFor({ id: 4, name: 'x' }, fields.who, () => 7), 7)
  assert.equal(tintFor({ id: 12, name: 'x' }, fields.who, none), 1)
  assert.equal(tintFor(null, fields.who, none), 0)
})
