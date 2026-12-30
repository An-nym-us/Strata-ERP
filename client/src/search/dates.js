// Filters by a date: the months, quarters and years one can tick, the conditions they stand for, and what a chart or a pivot
// table is set beside (the time before, or a year earlier). The conditions name their days from today on ('today =1d -1m'),
// so that a search that is kept under a name says "this month" and not the month in which it was kept.
import { or } from '../shared/domain.js'
import { session } from '../server/api.js'
import { faceOf } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { formatGroup } from '../shared/words.js'

const QUARTERS = ['first_quarter', 'second_quarter', 'third_quarter', 'fourth_quarter'] // as Odoo names them
const FARTHEST = 24 // months or years from now a view may offer

// What a view says the filter reaches to (Odoo's start_month="-2" end_month="0" start_year="-2" end_year="0").
export function reachOf(attrs) {
  const number = (text, otherwise) => (/^-?\d+$/u.test(text || '') ? Math.max(-FARTHEST, Math.min(FARTHEST, Number(text))) : otherwise)
  return { months: [number(attrs.start_month, -2), number(attrs.end_month, 0)], years: [number(attrs.start_year, -2), number(attrs.end_year, 0)] }
}

// 'month-1', 'first_quarter', 'year': { unit, at } where `at` is how many months or years from now, or the quarter from 0 on. Null for no option.
function readOption(option) {
  const quarter = QUARTERS.indexOf(option)
  if (quarter >= 0) {
    return { unit: 'quarter', at: quarter }
  }
  const match = /^(month|year)([+-]\d{1,2})?$/u.exec(option)
  return match && Math.abs(Number(match[2] || 0)) <= FARTHEST ? { unit: match[1], at: Number(match[2] || 0) } : null
}

const nowOf = (now) => new Date(faceOf(now)) // its UTC parts are what the person's clock shows
const nameOption = (unit, at) => (unit === 'quarter' ? QUARTERS[at] : unit + (at ? (at > 0 ? '+' : '') + at : ''))
// The year a month is in when none is said: last year's December is meant in January.
function yearOf({ unit, at }, now) {
  if (unit === 'year') {
    return at
  }
  return unit === 'month' ? Math.floor((nowOf(now).getUTCMonth() + at) / 12) : 0
}

// `count` of a unit more or fewer, as the conditions write it; nothing for none.
const steps = (count, unit) => (count ? ` ${count > 0 ? '+' : ''}${count}${unit}` : '')
// The time an option stands for in the year `year` (years from now): it starts `months` and `years` after `anchor` and is `long` months.
function periodOf(option, year, now) {
  const anchor = option.unit === 'month' ? 'today =1d' : 'today =1d =1m'
  const months = option.unit === 'month' ? option.at : option.unit === 'quarter' ? 3 * option.at : 0
  const years = year - (option.unit === 'month' ? yearOf(option, now) : 0)
  return { unit: option.unit, anchor, months, years, long: { month: 1, quarter: 3, year: 12 }[option.unit] }
}

// The times the ticked options stand for: each month and quarter in each year ticked, or the years by themselves.
// `beside`: 'previous' for as much time just before them, 'year' for the same a year earlier (as many as are ticked).
function periodsOf(chosen, now, beside = '') {
  const options = chosen.map(readOption).filter(Boolean)
  const years = options.filter((one) => one.unit === 'year')
  const parts = options.filter((one) => one.unit !== 'year')
  const of = (option) => (years.length ? years.map((year) => periodOf(option, year.at, now)) : [periodOf(option, yearOf(option, now), now)])
  const found = parts.length ? parts.flatMap(of) : years.map((year) => periodOf(year, year.at, now))
  if (!beside) {
    return found
  }
  const back = beside === 'year' ? 12 * Math.max(1, years.length) : parts.length ? parts.reduce((sum, one) => sum + (one.unit === 'quarter' ? 3 : 1), 0) : 12 * years.length
  return found.map((one) => ({ ...one, months: one.months - back }))
}

const textOf = (period, more = 0) => period.anchor + steps(period.months + more, 'm') + steps(period.years, 'y')

// The conditions the ticked options stand for; none for none.
export function dateDomain(field, chosen, beside = '', now = Date.now()) {
  return or(...periodsOf(chosen, now, beside).map((one) => [[field, '>=', textOf(one)], [field, '<', textOf(one, one.long)]]))
}

// When each of those times starts and ends, on the person's clock, the earliest first: [{ start, stop, unit }] in milliseconds.
export function dateSpans(chosen, beside = '', now = Date.now()) {
  const at = nowOf(now)
  return periodsOf(chosen, now, beside)
    .map((one) => {
      const month = (one.unit === 'month' ? at.getUTCMonth() : 0) + one.months + (12 * one.years)
      return { start: Date.UTC(at.getUTCFullYear(), month, 1), stop: Date.UTC(at.getUTCFullYear(), month + one.long, 1), unit: one.unit }
    })
    .sort((one, other) => one.start - other.start)
}

const DAY = { type: 'date' }
const wordOf = (span) => formatGroup(new Date(span.start).toISOString().slice(0, 10), DAY, span.unit)
// "December 2026 or Q1 2026": what the ticked options are called together.
export const dateWords = (chosen, beside = '', now = Date.now()) => dateSpans(chosen, beside, now).map(wordOf).join(` ${t('or')} `)

// What can be ticked, one list for each kind: [[{ name, label }]], months, quarters, years.
export function dateOptions({ months, years }, now = Date.now()) {
  const here = nowOf(now)
  const down = ([from, to]) => Array.from({ length: Math.max(0, to - from + 1) }, (_, at) => to - at)
  const monthName = (at) => new Intl.DateTimeFormat(session.lang || 'en', { month: 'long', timeZone: 'UTC' }).format(Date.UTC(here.getUTCFullYear(), here.getUTCMonth() + at, 1))
  return [
    down(months).map((at) => ({ name: nameOption('month', at), label: monthName(at) })),
    QUARTERS.map((name, at) => ({ name, label: `Q${at + 1}` })),
    down(years).map((at) => ({ name: nameOption('year', at), label: String(here.getUTCFullYear() + at) })),
  ]
}

// The options ticked after a press on one. A month or a quarter is of some year, so its own is ticked with it when there is
// none; and with the last year taken away nothing is left.
export function pressDate(chosen, option, now = Date.now()) {
  const said = readOption(option)
  if (!said) {
    return chosen
  }
  const isYear = (name) => name.startsWith('year')
  if (chosen.includes(option)) {
    const left = chosen.filter((one) => one !== option)
    return left.some(isYear) ? left : []
  }
  const year = nameOption('year', yearOf(said, now))
  return [...chosen, option, ...(isYear(option) || chosen.some(isYear) ? [] : [year])]
}

// What a view or an action ticks at the start ("month", "month,month-1", true for what the view says): real options, with their year.
export function startDates(said, otherwise, now = Date.now()) {
  const names = (typeof said === 'string' ? said : otherwise || 'month').split(',').map((one) => one.trim())
  return names.filter(readOption).reduce((chosen, one) => (chosen.includes(one) ? chosen : pressDate(chosen, one, now)), [])
}
