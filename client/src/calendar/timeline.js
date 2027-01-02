// What a calendar and a Gantt chart work out with no screen and no server: how much time is shown
// and its divisions, which records lie in it, where each stands, and what must move along when one
// is moved. Time is counted in "faces" (moments.js): a moment's place on the person's own clock.
import { session } from '../server/api.js'
import { and, or } from '../shared/domain.js'
import { withCurrencies } from '../shared/money.js'
import { faceOf, faceOfValue, formatDate, pad, shownTime, valueOfFace } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { weekOf } from '../shared/words.js'
import { written } from '../views/pyexpr.js'
import { findAll } from '../views/xml.js'

export const MINUTE = 60000
export const HOUR = 60 * MINUTE
export const DAY = 24 * HOUR
export const MOST = 1000 // records drawn one by one; with more than this in sight their numbers are drawn
export const TINTS = 12 // colours there are, the first of them none

// From the widest to the closest look.
export const SCALES = ['year', 'quarter', 'month', 'week', 'day', 'hour']
export const scaleName = (scale) => ({ year: t('Year'), quarter: t('Quarter'), month: t('Month'), week: t('Week'), day: t('Day'), hour: t('Hour') })[scale]

// The day a week begins with where the person is, 0 for Sunday: what the browser knows of their
// country; Monday where it does not say.
export function firstWeekday(language = typeof navigator === 'object' ? navigator.language : '') {
  try {
    const place = new Intl.Locale(language)
    const week = place.getWeekInfo ? place.getWeekInfo() : place.weekInfo
    return week ? week.firstDay % 7 : 1
  } catch {
    return 1
  }
}

const at = (year, month, day = 1) => Date.UTC(year, month, day)
export const dayOf = (face) => Math.floor(face / DAY) * DAY
export const weekStart = (face, first) => dayOf(face) - (((new Date(face).getUTCDay() - first + 7) % 7) * DAY)

// The time a scale shows around a moment: { start, stop }, its end not included.
export function windowOf(scale, face, first = 1) {
  const day = new Date(face)
  const [year, month] = [day.getUTCFullYear(), day.getUTCMonth()]
  switch (scale) {
    case 'year':
      return { start: at(year, 0), stop: at(year + 1, 0) }
    case 'quarter':
      return { start: at(year, month - (month % 3)), stop: at(year, month - (month % 3) + 3) }
    case 'month':
      return { start: at(year, month), stop: at(year, month + 1) }
    case 'week':
      return { start: weekStart(face, first), stop: weekStart(face, first) + (7 * DAY) }
    case 'day':
      return { start: dayOf(face), stop: dayOf(face) + DAY }
    default:
      return { start: Math.floor(face / HOUR) * HOUR, stop: (Math.floor(face / HOUR) * HOUR) + HOUR }
  }
}

// The moment as many windows later (or, below 0, earlier). A month from the 31st is the last of the next.
export function stepped(scale, face, count) {
  const months = { year: 12, quarter: 3, month: 1 }[scale]
  if (!months) {
    return face + (count * { week: 7 * DAY, day: DAY, hour: HOUR }[scale])
  }
  const day = new Date(face)
  const month = day.getUTCMonth() + (count * months)
  const last = new Date(at(day.getUTCFullYear(), month + 1, 0)).getUTCDate()
  return at(day.getUTCFullYear(), month, Math.min(day.getUTCDate(), last)) + (face - dayOf(face))
}

const worded = (face, how) => new Intl.DateTimeFormat(session.lang || 'en', { ...how, timeZone: 'UTC' }).format(new Date(face))
export const monthName = (face, how = 'long') => worded(face, { month: how })
export const weekdayName = (face, how = 'short') => worded(face, { weekday: how })
export const timeText = (face) => shownTime(new Date(face).getUTCHours(), new Date(face).getUTCMinutes())

// The moment now, on the person's clock.
export const nowFace = () => faceOf(Date.now())
// A day said short, "12 Mar" or "Mar 12" as the person's language has it, with its year when that is not this one.
export const dayText = (face, now = nowFace()) => worded(face, { day: 'numeric', month: 'short', ...(new Date(face).getUTCFullYear() === new Date(now).getUTCFullYear() ? {} : { year: 'numeric' }) })
const dateText = (face) => formatDate(new Date(face).toISOString())

// What the window is called, above the view.
export function windowName(scale, { start, stop }) {
  switch (scale) {
    case 'year':
      return worded(start, { year: 'numeric' })
    case 'quarter':
      return `${monthName(start)} – ${worded(stop - DAY, { month: 'long', year: 'numeric' })}`
    case 'month':
      return worded(start, { month: 'long', year: 'numeric' })
    case 'week':
      return `${worded(start, { month: 'short', day: 'numeric' })} – ${worded(stop - DAY, { month: 'short', day: 'numeric', year: 'numeric' })}`
    case 'day':
      return worded(start, { weekday: 'long', month: 'long', day: 'numeric', year: 'numeric' })
    default:
      return `${worded(start, { weekday: 'short', month: 'short', day: 'numeric', year: 'numeric' })}, ${timeText(start)}`
  }
}

// How far a chart wider than the screen starts scrolled: so that now stands in the middle of the part in sight, with what is late
// just before it. `nowAt`: where now is, null when another time is shown, which starts at its beginning.
export const scrolledTo = (nowAt, inSight) => (nowAt === null ? 0 : Math.max(0, nowAt - (inSight / 2)))

const LETTER = 7 // pixels: about as wide as a letter of a column's name is
// Every how many columns of a Gantt chart one is named, so that each name has room: 1 on a wide screen, more on a phone,
// always such that the same hours or months are named again.
export function namedEvery(cells, width) {
  const longest = Math.max(...cells.map((one) => one.label.length))
  const room = width / cells.length
  return [1, 2, 3, 4, 6].find((step) => step * room >= longest * LETTER) || 12
}

// The divisions of a Gantt chart's window: `cells`, the columns, under `heads`, what several of
// them are part of. Each: { start, stop, label, off } (off: a weekend).
export function divisions(scale, window, first = 1) {
  const cut = (after, label, from = window.start) => {
    const out = []
    for (let start = from; start < window.stop; start = after(start)) {
      const [begin, stop] = [Math.max(start, window.start), Math.min(after(start), window.stop)]
      out.push({ start: begin, stop, label: label(start), off: stop - begin <= DAY && [0, 6].includes(new Date(begin).getUTCDay()) })
    }
    return out
  }
  const by = (length) => (start) => start + length
  const month = (start) => stepped('month', start, 1)
  const hours = (start) => timeText(start).replace(':00', '').replace(/^0(?=\d )/u, '') // "9 AM", or "09" where the day has 24
  const days = (how) => cut(by(DAY), (start) => worded(start, how))
  switch (scale) {
    case 'year':
      return { heads: cut((start) => stepped('quarter', start, 1), (start) => `Q${(new Date(start).getUTCMonth() / 3) + 1}`), cells: cut(month, (start) => monthName(start, 'short')) }
    case 'quarter':
      return { heads: cut(month, (start) => monthName(start)), cells: cut(by(7 * DAY), (start) => `W${weekOf(new Date(start + (((8 - first) % 7) * DAY)))}`, weekStart(window.start, first)) }
    case 'month':
      return { heads: cut(by(7 * DAY), (start) => `W${weekOf(new Date(start + (((8 - first) % 7) * DAY)))}`, weekStart(window.start, first)), cells: days({ day: 'numeric' }) }
    case 'week':
      return { heads: days({ weekday: 'short', day: 'numeric' }), cells: cut(by(6 * HOUR), hours) }
    case 'day':
      return { heads: cut(by(DAY), (start) => worded(start, { weekday: 'long', day: 'numeric' })), cells: cut(by(HOUR), hours) }
    default:
      return { heads: cut(by(15 * MINUTE), (start) => timeText(start)), cells: cut(by(5 * MINUTE), (start) => `:${pad(new Date(start).getUTCMinutes())}`) }
  }
}

// What a drag at a scale moves by: never finer than one can aim; or the step the view names for it, by Odoo's words
// (precision="{'day': 'hour:half', 'week': 'day'}").
const SNAPS = { year: DAY, quarter: DAY, month: DAY, week: HOUR, day: 15 * MINUTE, hour: MINUTE }
const STEPS = { hour: HOUR, 'hour:full': HOUR, 'hour:half': 30 * MINUTE, 'hour:quarter': 15 * MINUTE, day: DAY, 'day:full': DAY, 'day:half': 12 * HOUR }
const stepsOf = (precision) => Object.fromEntries(Object.entries(written(precision, {}, null) || {}).map(([scale, step]) => [scale, STEPS[step]]))
export const snapAt = ({ steps = {} }, scale) => steps[scale] || SNAPS[scale]
export const snapped = (length, snap) => Math.round(length / snap) * snap

// ---- the records --------------------------------------------------------------------------

// What a <calendar> or <gantt> view says: the fields that hold its times, what to show, what may be done.
export function timeParts(arch, fields) {
  const own = (name) => (name && Object.hasOwn(fields, name) ? name : '')
  const on = (value, otherwise) => (value === undefined ? otherwise : !['0', 'false', 'False'].includes(value))
  const { attrs } = arch
  const shown = findAll(arch, 'field').filter((node) => own(node.attrs.name))
  const parts = {
    start: own(attrs.date_start),
    stop: own(attrs.date_stop),
    delay: own(attrs.date_delay),
    allDay: own(attrs.all_day),
    tint: own(attrs.color),
    progress: own(attrs.progress),
    rows: own((attrs.default_group_by || '').split(',')[0].trim()),
    before: own(attrs.dependency_field), // what a record waits for
    after: own(attrs.dependency_inverted_field), // what waits for it
    done: own(attrs.done_field), // has a value once a record is done
    whole: own(attrs.whole_field), // what a record is part of, whose end its records decide
    firstStart: own(attrs.first_date_start), // when it was planned first
    firstStop: own(attrs.first_date_stop),
    scale: attrs.mode || attrs.default_scale || 'month',
    scales: (attrs.scales || '').split(',').map((one) => one.trim()).filter((one) => SCALES.includes(one)),
    most: Number(attrs.event_limit) || 0,
    hideTime: on(attrs.hide_time, false),
    quick: on(attrs.quick_create, true),
    steps: stepsOf(attrs.precision), // what a drag moves by at the scales the view names
    fields: shown,
  }
  const dated = parts.start ? fields[parts.start].type : ''
  const named = Object.hasOwn(fields, 'name') ? ['name'] : []
  const names = [...named, parts.start, parts.stop, parts.delay, parts.allDay, parts.tint, parts.progress, parts.rows, parts.before, parts.after, parts.done, parts.whole, parts.firstStart, parts.firstStop, ...shown.map((node) => node.attrs.name)]
  return { ...parts, type: dated, names: withCurrencies(names.filter(Boolean), fields) }
}

// The records that lie in a window, at least in part. One with only an end or only a beginning
// stands at that (`points`: whether the view shows such ones).
export function inWindow(parts, { start, stop }, points = true) {
  const value = (face) => valueOfFace(face, parts.type)
  const [from, to] = [value(start), value(stop)]
  const begins = [[parts.start, '>=', parts.delay ? value(start - (31 * DAY)) : from], [parts.start, '<', to]]
  if (!parts.stop) {
    return begins
  }
  const whole = [[parts.start, '<', to], [parts.stop, '>=', from]]
  if (!points) {
    return whole
  }
  return or(whole, and([[parts.stop, '=', false]], begins), and([[parts.start, '=', false]], [[parts.stop, '>=', from], [parts.stop, '<', to]]))
}

// Where a record stands in time: { start, stop, whole } or null for one without a time. `whole`:
// it is of days, with no hours. `points`: one with only one of its two times stands at that.
export function timesOf(record, parts, points = true) {
  const first = record[parts.start]
  const last = parts.stop ? record[parts.stop] : null
  if ((!first && !last) || (!points && !(first && last))) {
    return null
  }
  const days = parts.type === 'date'
  const whole = days || Boolean(parts.allDay && record[parts.allDay])
  if (whole) {
    const start = dayOf(faceOfValue(first || last))
    return { start, stop: Math.max(start, dayOf(faceOfValue(last || first))) + DAY, whole }
  }
  const start = first ? faceOfValue(first) : faceOfValue(last) - HOUR
  const stop = last ? faceOfValue(last) : start + (parts.delay && record[parts.delay] ? record[parts.delay] * HOUR : HOUR)
  return { start, stop: Math.max(stop, start), whole }
}

// When a record was planned first, as timesOf; null where the view keeps no first plan or the record has none.
export const firstTimesOf = (record, parts) => (parts.firstStart && parts.firstStop ? timesOf(record, { ...parts, start: parts.firstStart, stop: parts.firstStop }, false) : null)

// The values that put a record there. What it has no field for, and a time it did not have, is left out.
export function valuesAt(parts, { start, stop, whole }, record = null) {
  const days = parts.type === 'date'
  const value = (face) => valueOfFace(face, parts.type)
  const out = {}
  if (!record || record[parts.start]) {
    out[parts.start] = value(start)
  }
  if (parts.stop && (!record || record[parts.stop])) {
    out[parts.stop] = value(whole ? stop - (days ? DAY : MINUTE) : stop)
  } else if (parts.delay) {
    out[parts.delay] = (stop - start) / HOUR
  }
  if (parts.allDay && !record) {
    out[parts.allDay] = Boolean(whole)
  }
  return out
}

// "Dec 11, 2:00 PM - 4:30 PM" in the person's own formats, for a record's card and while it is dragged.
export function spanText({ start, stop, whole }) {
  if (whole) {
    return stop - start <= DAY ? dateText(start) : `${dateText(start)} – ${dateText(stop - DAY)}`
  }
  const one = `${dateText(start)} ${timeText(start)}`
  if (stop === start) {
    return one
  }
  return `${one} – ${dayOf(start) === dayOf(stop) ? '' : `${dateText(stop)} `}${timeText(stop)}`
}

function agendaTime({ start, stop, whole }) {
  if (whole) {
    return stop - start <= DAY ? t('All day') : t('until {0}', dateText(stop - DAY))
  }
  if (dayOf(start) === dayOf(stop)) {
    return stop === start ? timeText(start) : `${timeText(start)} – ${timeText(stop)}`
  }
  return `${timeText(start)}, ${t('until {0}', `${dateText(stop)} ${timeText(stop)}`)}`
}

// A phone's agenda: the events under the day they begin on, the soonest first. Of an event over several days each says
// when it ends; one of the day alone says its times. Gives [{ day, label, events: [{ event, when }] }].
export function agendaOf(events) {
  const days = new Map()
  for (const event of [...events].sort((one, other) => one.start - other.start)) {
    const day = dayOf(event.start)
    if (!days.has(day)) {
      days.set(day, { day, label: worded(day, { weekday: 'long', month: 'long', day: 'numeric' }), events: [] })
    }
    days.get(day).events.push({ event, when: agendaTime(event) })
  }
  return [...days.values()]
}

// The number of the colour a value has: a colour's own number, or one that the same value always
// gets. `tintOf` gives the colour a linked record was given, which comes first.
export function tintFor(value, field, tintOf) {
  if (value === null || value === undefined || value === false || value === '') {
    return 0
  }
  if (field.type === 'many2one') {
    const id = value.id || value
    return tintOf(field, id) % TINTS || 1 + ((id - 1) % (TINTS - 1))
  }
  if (field.type === 'selection') {
    return 1 + (Math.max(0, field.selection.findIndex((choice) => choice.value === value)) % (TINTS - 1))
  }
  return Math.abs(Number(value)) % TINTS
}

// ---- where they are drawn -----------------------------------------------------------------

// Puts bars in lanes so that none lies on another: gives each `lane`, the first that is free.
// The bars are { start, stop } in any unit; gives how many lanes there are.
export function packLanes(bars, gap = 0) {
  const ends = []
  for (const bar of [...bars].sort((one, other) => one.start - other.start || other.stop - one.stop)) {
    const free = ends.findIndex((end) => end <= bar.start)
    bar.lane = free < 0 ? ends.length : free
    ends[bar.lane] = bar.stop + gap
  }
  return ends.length
}

// The weeks a month's calendar shows: its own, with the days before and after that fill them.
export function weeksOf(window, first) {
  const out = []
  for (let start = weekStart(window.start, first); start < window.stop; start += 7 * DAY) {
    out.push(start)
  }
  return out
}

// One row of `days` days with its bars: { bars: [{ event, from, span, lane, begins, ends }], hidden:
// how many each day has beyond the `most` lanes there is room for }. A day with some hidden gives
// its last lane to the words that say so.
export function rowOf(events, start, days, most) {
  const bars = events
    .filter((event) => event.start < start + (days * DAY) && (event.stop > start || event.start >= start))
    .map((event) => {
      const from = Math.max(0, Math.floor((event.start - start) / DAY))
      const to = Math.min(days, Math.max(from + 1, Math.ceil((event.stop - start) / DAY)))
      return { event, from, span: to - from, start: from, stop: to, begins: event.start >= start, ends: event.stop <= start + (days * DAY) }
    })
  packLanes(bars)
  const deepest = (day) => Math.max(0, ...bars.filter((bar) => bar.from <= day && day < bar.from + bar.span).map((bar) => bar.lane + 1))
  const room = Array.from({ length: days }, (_, day) => (deepest(day) > most ? most - 1 : most))
  const fits = (bar) => room.slice(bar.from, bar.from + bar.span).every((lanes) => bar.lane < lanes)
  // A bar that does not fit on one of its days is left out on all of them, and counted there.
  const shown = bars.filter(fits)
  const hidden = room.map((_, day) => bars.filter((bar) => !shown.includes(bar) && bar.from <= day && day < bar.from + bar.span).length)
  return { bars: shown, hidden }
}

// The records of one day side by side where they overlap: { event, top, height: parts of the day,
// column, columns, begins, ends }. One of no length is as tall as `least`.
export function dayOfTimes(events, day, least) {
  const blocks = events
    .filter((event) => event.start < day + DAY && (event.stop > day || event.start === day))
    .map((event) => {
      const start = Math.max(event.start, day)
      return { event, start, stop: Math.min(Math.max(event.stop, start + least), day + DAY), begins: event.start >= day, ends: event.stop <= day + DAY }
    })
    .sort((one, other) => one.start - other.start || other.stop - one.stop)
  let knot = []
  let until = -Infinity
  const close = () => {
    const columns = packLanes(knot)
    knot.forEach((block) => Object.assign(block, { column: block.lane, columns, top: (block.start - day) / DAY, height: (block.stop - block.start) / DAY }))
    knot = []
  }
  for (const block of blocks) {
    if (block.start >= until) {
      close()
      until = -Infinity
    }
    knot.push(block)
    until = Math.max(until, block.stop)
  }
  close()
  return blocks
}

// Where a time stands in a window `width` pixels wide: { left, width, begins, ends }, cut off at the window's edges and never
// narrower than `least`; null when none of it is in the window.
export function placeIn(window, width, { start, stop }, least = 0) {
  if (start >= window.stop || stop < window.start || (stop === window.start && start < stop)) {
    return null
  }
  const scale = width / (window.stop - window.start)
  const left = (Math.max(start, window.start) - window.start) * scale
  return { left, width: Math.max(((Math.min(stop, window.stop) - window.start) * scale) - left, least), begins: start >= window.start, ends: stop <= window.stop }
}

// The rows of a Gantt chart: each { key, label, value, bars, lanes, top, height } with its bars at
// { event, left, width, lane, begins, ends } in pixels of a window `width` wide. `groupsOf(event)`
// gives the rows an event is in, as { key, label, value }. A bar has its lane for itself also where `takes(event)` says more
// is drawn of it: { times: [{ start, stop }], beside: pixels after its end }. `head`: room above a row's bars.
export function ganttRows(events, window, width, groupsOf, { lane, pad: edge, least, head = 0 }, takes = () => ({ times: [], beside: 0 })) {
  const rows = new Map()
  for (const event of events) {
    const place = placeIn(window, width, event, least)
    const { times, beside } = takes(event)
    const more = times.map((one) => placeIn(window, width, one, least)).filter(Boolean)
    if (!place && !more.length) {
      continue
    }
    const all = [...(place ? [{ ...place, width: place.width + beside }] : []), ...more]
    const taken = { start: Math.min(...all.map((one) => one.left)), stop: Math.max(...all.map((one) => one.left + one.width)) }
    for (const group of groupsOf(event)) {
      if (!rows.has(group.key)) {
        rows.set(group.key, { ...group, bars: [] })
      }
      rows.get(group.key).bars.push({ event, key: `${group.key}/${event.id}`, away: !place, ...(place || more[0]), ...taken })
    }
  }
  let top = 0
  return [...rows.values()].map((row) => {
    const lanes = Math.max(1, packLanes(row.bars, 2))
    const placed = { ...row, lanes, top, height: (lanes * lane) + (2 * edge) + head }
    top += placed.height
    return placed
  })
}

// ---- what waits for what --------------------------------------------------------------------

// Where the records that wait for a moved one must go, each as far as it has to and no further,
// and those that wait for them in turn; not one that is done. `nodes`: id -> { start, stop, done, next: [ids] },
// the moved one with its new times. Gives [{ id, start, stop }]. Where all of them keep their gaps: carriedBy (plan.js).
export function pushedBy(nodes, id) {
  const out = new Map()
  const queue = [id]
  for (let rounds = 0; queue.length && rounds < 100000; rounds += 1) {
    const from = queue.shift()
    const { stop } = out.get(from) || nodes.get(from)
    for (const next of nodes.get(from).next) {
      const node = nodes.get(next)
      const now = out.get(next) || node
      if (next !== id && node && !node.done && node.start !== null && now.start < stop) {
        out.set(next, { id: next, start: stop, stop: stop + (node.stop - node.start) })
        queue.push(next)
      }
    }
  }
  return [...out.values()]
}
// A moment in an address: "2026-12-11", or with its hour "2026-12-11T14".
export const placeText = (face) => new Date(face).toISOString().slice(0, 13).replace('T00', '')
export function placeFrom(text) {
  const found = /^(\d{4}-\d{2}-\d{2})(?:T(\d{2}))?$/u.exec(text)
  const face = found ? Date.parse(`${found[1]}T${found[2] || '00'}:00:00Z`) : NaN
  return Number.isNaN(face) ? null : face
}

// What the server grouped by, "2026-12-11" or "2026-12-11 14:00:00" on the person's clock, as a face.
export const faceFrom = (value) => Date.parse(`${String(value).slice(0, 10)}T${String(value).slice(11, 19) || '00:00:00'}Z`)

// How many records each day has, by the day it is (its face), for a calendar that shows numbers.
// `groups`: the server's, [["2026-12-11", 5], ...]; without them, counted from the records drawn.
export function perDay(events, { start, stop }, groups = null) {
  const days = new Map()
  if (groups) {
    groups.filter(([value]) => value).forEach(([value, count]) => days.set(dayOf(faceFrom(value)), count))
    return days
  }
  for (const event of events) {
    for (let day = Math.max(dayOf(event.start), start); day < stop && (day < event.stop || day === dayOf(event.start)); day += DAY) {
      days.set(day, (days.get(day) || 0) + 1)
    }
  }
  return days
}
