// The times a tile can be about, turned into two moments on the person's own clock: a period, kept as a word ("month"), so that a
// dashboard published in March is about May in May, or from one day to another, as a reader chooses it ("2026-11-01~2026-11-30"). And
// what comes of a time: its name, the one it is compared with, and the one before or after it.
import { session } from '@client/server/api.js'
import { faceOf, valueOfFace } from '@client/server/moments.js'
import { t } from '@client/shared/texts.js'
import { formatGroup } from '@client/shared/words.js'

const DAY = 86400000 // milliseconds; on the face of a clock every day has as many (moments.js)
const WEEK = 7 * DAY
const NO_DAY = Date.UTC(10000, 0, 1) // the first one that cannot be written: a year has four digits

// By the word the server knows (DashboardContent.cpp), in the order they are offered.
export const PERIODS = [
  ['', t('At any time')],
  ['today', t('Today')],
  ['week', t('This week')],
  ['month', t('This month')],
  ['quarter', t('This quarter')],
  ['year', t('This year')],
  ['last_month', t('Last month')],
  ['last_30', t('The last 30 days')],
  ['last_365', t('The last 365 days')],
  ['next_7', t('Today and the 6 days after')],
  ['late', t('Before today')],
]
export const ANY = 'any' // at any time, where a reader takes the period of a tile off
const isPeriod = (time) => time === ANY || PERIODS.some(([key]) => key === time)

// The first moment of today as the person's clock shows it: what a period is worked out from, and another one tomorrow.
export function todayFace(now = Date.now()) {
  const face = faceOf(now)
  return face - (face % DAY)
}

const dayText = (face) => new Date(face).toISOString().slice(0, 10)
// From one day to another, both counted, as it is kept. `ends`: as endsOf gives them.
export const rangeOf = ([from, to]) => `${dayText(from)}~${dayText(to - DAY)}`
// From the first moment of a range to the first one after it; null for what is none.
function endsOfRange(text) {
  const days = /^([1-9]\d{3}-\d{2}-\d{2})~([1-9]\d{3}-\d{2}-\d{2})$/u.exec(text)?.slice(1) || []
  const [from, last] = days.map((day) => Date.parse(`${day}T00:00:00Z`))
  const areDays = days.length > 0 && from <= last && dayText(from) === days[0] && dayText(last) === days[1] // 31 June is read as 1 July
  return areDays ? [from, last + DAY] : null
}
export const isTime = (text) => isPeriod(text) || Boolean(endsOfRange(text))

// From the first moment of a time to the first one after it; null where it has no such end.
function endsOf(time, today) {
  const day = new Date(today)
  const [year, month] = [day.getUTCFullYear(), day.getUTCMonth()]
  const months = (first, many) => [Date.UTC(year, first, 1), Date.UTC(year, first + many, 1)]
  const monday = today - (((day.getUTCDay() + 6) % 7) * DAY) // as the weeks of a chart begin
  const quarter = month - (month % 3)
  return {
    today: [today, today + DAY],
    week: [monday, monday + WEEK],
    month: months(month, 1),
    quarter: months(quarter, 3),
    year: months(0, 12),
    last_month: months(month - 1, 1),
    last_30: [today - (29 * DAY), today + DAY],
    last_365: [today - (364 * DAY), today + DAY],
    next_7: [today, today + WEEK],
    late: [null, today],
  }[time] || endsOfRange(time)
}

// The conditions for a date that lies between these; none for the end there is not, as after the last day that can be written.
export const between = (field, [from, to]) => [...(from === null ? [] : [[field.name, '>=', valueOfFace(from, field.type)]]), ...(to >= NO_DAY ? [] : [[field.name, '<', valueOfFace(to, field.type)]])]
// The conditions for a date that lies in a time; none for any time. A field that is not there is a mistake, not "any time". `field`:
// { name, type }; `today`: todayFace().
export const periodDomain = (field, time, today) => (!time || time === ANY ? [] : between(field, endsOf(time, today)))

// ---- one time after the other ----

// As many months later, on the same day or the last one that month has: a month before 31 March is 28 February.
function monthsLater(face, many) {
  const day = new Date(face)
  const [year, month] = [day.getUTCFullYear(), day.getUTCMonth() + many]
  return Date.UTC(year, month, Math.min(day.getUTCDate(), new Date(Date.UTC(year, month + 1, 0)).getUTCDate()))
}
// The same for a time of whole days: its last day is moved, and not the first moment after it, which is in another month.
const daysMoved = ([from, to], move) => [move(from), move(to - DAY) + DAY]

// How many months a time is long that is a month, a quarter or a year of the calendar; 0 for any other.
function monthsIn([from, to]) {
  const [first, end] = [new Date(from), new Date(to)]
  const many = (12 * (end.getUTCFullYear() - first.getUTCFullYear())) + end.getUTCMonth() - first.getUTCMonth()
  const isWhole = first.getUTCDate() === 1 && end.getUTCDate() === 1 && [1, 3, 12].includes(many)
  return isWhole && first.getUTCMonth() % many === 0 ? many : 0
}
const PART = { 1: 'month', 3: 'quarter', 12: 'year' } // of the calendar, by its months
const RUNNING = ['today', 'week', 'month', 'quarter', 'year'] // those today is in
const CAN_MOVE = [...RUNNING, 'last_month']
export const canMove = (time) => CAN_MOVE.includes(time) || Boolean(endsOfRange(time))
// From one day to another by the word of the period that has these days now; any other time as it is.
const wordOf = (time, today) => CAN_MOVE.find((period) => rangeOf(endsOf(period, today)) === time) || time

// The time that is one such time later, or `by` -1 earlier: the month before a month, as many days for from one day to another. There and
// back is where it began, in the same words, but for days that come to a whole month: from there it goes on by months.
export function movedBy(time, by, today) {
  const ends = endsOf(time, today)
  const many = monthsIn(ends)
  const next = rangeOf(many ? ends.map((face) => monthsLater(face, by * many)) : ends.map((face) => face + (by * (ends[1] - ends[0]))))
  return isTime(next) ? wordOf(next, today) : time // else past the last year there is
}

// What a time is called: "This month", "November 2026", "3 to 9 November 2026" in the words of the language.
export function timeName(time) {
  const ends = time ? endsOfRange(time) : null
  if (!ends) {
    return time === ANY ? PERIODS[0][1] : PERIODS.find(([key]) => key === (time || ''))[1]
  }
  const many = monthsIn(ends)
  if (many) {
    return formatGroup(dayText(ends[0]), { type: 'date' }, PART[many])
  }
  return new Intl.DateTimeFormat(session.lang || 'en', { day: 'numeric', month: 'long', year: 'numeric', timeZone: 'UTC' }).formatRange(ends[0], ends[1] - DAY)
}

// ---- what a time is compared with ----

const LAST = { // what "the time before" is called: of a time that is running, up to the day it is now
  today: t('yesterday'),
  week: t('last week up to the same day'),
  month: t('last month up to the same day'),
  quarter: t('last quarter up to the same day'),
  year: t('last year up to the same day'),
}
const BEFORE = { 1: t('the month before'), 3: t('the quarter before'), 12: t('the year before') }

const daysBefore = (many) => (many === 1 ? t('the day before') : t('the {0} days before', many))
const WEEKS_OF_YEAR = 52 // a week is compared with one that begins on the same day of the week
const isWeek = ([from, to]) => to - from === WEEK && new Date(from).getUTCDay() === 1
// What moves a day of a time to where the time it is compared with has it. `whole`: how many months it is long (monthsIn).
function moveBack(time, [from, to], whole, isYear) {
  if (canMove(time) && isWeek([from, to])) {
    return (face) => face - ((isYear ? WEEKS_OF_YEAR : 1) * WEEK)
  }
  const months = isYear ? 12 : { month: 1, quarter: 3, year: 12 }[time] || whole
  return months ? (face) => monthsLater(face, -months) : (face) => face - (to - from)
}

// The time a time is compared with: { ends, soFar: the ends of the one looked at as far as it is over, null where that is all of it,
// words }. Null where nothing comes before it. `against`: 'before', or 'year' for the same a year earlier. One that is running is compared
// up to the end of today, or every month would look bad until its last day; also where it was `chosen` from its first day to its last.
export function comparedWith(chosen, against, today) {
  const time = wordOf(chosen, today)
  const ends = time && time !== ANY ? endsOf(time, today) : null
  if (!ends || ends[0] === null) {
    return null
  }
  const isRunning = RUNNING.includes(time)
  const over = isRunning ? [ends[0], today + DAY] : ends
  const soFar = over[1] < ends[1] ? over : null
  const whole = isRunning || !canMove(time) ? 0 : monthsIn(ends)
  const move = moveBack(time, ends, whole, against === 'year')
  const words = against === 'year' ? (soFar ? t('a year earlier up to the same day') : t('a year earlier')) : LAST[time] || BEFORE[whole] || daysBefore((ends[1] - ends[0]) / DAY)
  return { ends: whole ? ends.map(move) : daysMoved(over, move), soFar, words }
}
