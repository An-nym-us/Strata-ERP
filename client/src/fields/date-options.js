// What a view's options="{...}" say of a day or a moment: how much of it is shown and typed, between which days, and which
// other field is the other end of it. A day is "2026-12-31", a moment is UTC, and days are counted on the person's clock.
import { faceOf, formatDate, fromBox, toBox, valueOfFace } from '../server/moments.js'
import { formatValue, precisionOf } from '../shared/format.js'
import { t } from '../shared/texts.js'
import { optionsOf } from '../views/views.js'

const DAY_MINUTES = 1440
// What a day is picked by: how many letters of "2026-12-31" that is, and what makes a whole day of them again.
const PICKED_BY = { days: 'date', months: 'month', years: 'year' }
const LETTERS = { date: 10, month: 7, year: 4 }
const FIRST_DAY = { date: '', month: '-01', year: '-01-01' }

// Yes and no as Python has them: 1 and 0 count too.
const isYes = (said) => said === true || said === 1
const isNo = (said) => said === false || said === 0

// Whether a text is a day there is: "2026-02-30" is none.
function isDay(text) {
  const at = typeof text === 'string' && text.length === LETTERS.date ? Date.parse(`${text}T00:00:00Z`) : NaN
  return !Number.isNaN(at) && new Date(at).toISOString().startsWith(text)
}

// The day it is where the person is.
export const dayNow = (now = Date.now()) => valueOfFace(faceOf(now), 'date')

// The options of a day or a moment, what is wrongly written counted as not said: `min` and `max` are a day, 'today' or '';
// `pickedBy` is 'date', 'month' or 'year'; `rounding` is in minutes that fill a day evenly, 0 for none. A moment always shows
// something: without its time it shows its day. Two are taken and change nothing: max_precision, how far a calendar zooms
// out, which the browser's own calendar does not know, and numeric, as dates are always written in figures here.
export function dateOptions(attrs) {
  const said = optionsOf(attrs)
  const limit = (text) => (text === 'today' || isDay(text) ? text : '')
  const showsTime = !isNo(said.show_time)
  return {
    min: limit(said.min_date),
    max: limit(said.max_date),
    warnsFuture: isYes(said.warn_future),
    pickedBy: Object.hasOwn(PICKED_BY, String(said.min_precision)) ? PICKED_BY[said.min_precision] : 'date',
    rounding: Number.isInteger(said.rounding) && said.rounding > 0 && DAY_MINUTES % said.rounding === 0 ? said.rounding : 0,
    showsTime,
    showsDate: !showsTime || !isNo(said.show_date),
    showsSeconds: !isNo(said.show_seconds),
    alwaysRange: isYes(said.always_range),
  }
}

// What a field is typed in with: 'date', 'time' or 'datetime-local', as the browser calls its boxes, or 'month' or 'year'.
export function boxKind(said, field) {
  if (said.pickedBy !== 'date' || field.type !== 'datetime' || !said.showsTime) {
    return said.pickedBy
  }
  return said.showsDate ? 'datetime-local' : 'time'
}

// The day of a field's value on the person's clock; '' where there is none.
function dayOf(value, field) {
  if (field.type === 'datetime') {
    return toBox(value).slice(0, LETTERS.date)
  }
  return field.type === 'date' && isDay(value) ? value : ''
}

// A day, or its month or year alone, in the person's manner of writing dates: a day with other figures in every part is
// written, its day is taken out with the mark beside it, and the month and the year are put in.
function partText(day, kind) {
  if (kind !== 'month') {
    return kind === 'year' ? day.slice(0, LETTERS.year) : formatDate(day)
  }
  const [year, month] = day.split('-')
  return formatDate('2001-02-03').replace(/\D03|03\D/u, '').replace('02', month).replace('2001', year)
}

// How a value reads with the options of its view; without any as it always does (formatValue in format.js).
export function dayText(value, field, attrs) {
  const whole = formatValue(value, field, precisionOf(attrs))
  const day = dayOf(value, field)
  const kind = boxKind(dateOptions(attrs), field)
  if (day && (kind === 'month' || kind === 'year')) {
    return partText(day, kind)
  }
  return day && kind === 'time' ? whole.slice(whole.indexOf(' ') + 1) : whole
}

// What the box of a field holds for its value: a month as "2026-12", a year as "2026", the rest as the browser writes it.
export function boxText(value, field, said) {
  const kind = boxKind(said, field)
  const end = said.showsSeconds ? 19 : 16
  if (kind === 'datetime-local' || kind === 'time') {
    return toBox(value).slice(kind === 'time' ? 11 : 0, end)
  }
  // A whole day stands there as it is, also one of a year of five figures: the server says what is wrong with it.
  return kind === 'date' && field.type === 'date' ? value || '' : dayOf(value, field).slice(0, LETTERS[kind])
}

// A moment as a box writes it, taken to the nearest of the steps a day has, and never into the next day. What is no moment (a
// year of five figures) is left as it is.
function roundedText(text, minutes) {
  if (!/^\d{4}-/u.test(text)) {
    return text
  }
  const step = minutes * 60000
  const at = Date.parse(`${text}Z`)
  const near = new Date(Math.round(at / step) * step).toISOString()
  const kept = near.startsWith(text.slice(0, LETTERS.date)) ? near : new Date(Math.floor(at / step) * step).toISOString()
  return kept.slice(0, 19)
}

// What a box holds, as the server takes it; null for an empty one. `before` is the value there was: a moment keeps what the box
// does not show of it, its time or its day. Where there was none it is the start of the day, or today.
export function valueOfBox(text, { field, said, before }, now = Date.now()) {
  if (!text) {
    return null
  }
  const kind = boxKind(said, field)
  if (field.type === 'date') {
    return text + FIRST_DAY[kind]
  }
  const [day, clock] = (toBox(before) || `${dayNow(now)}T00:00:00`).split('T')
  if (kind !== 'datetime-local' && kind !== 'time') {
    return fromBox(`${text}${FIRST_DAY[kind]}T${clock}`)
  }
  const whole = kind === 'time' ? `${day}T${text}` : text
  return fromBox(said.rounding ? roundedText(whole, said.rounding) : whole)
}

const limitDay = (limit, now) => (limit === 'today' ? dayNow(now) : limit)

// Between what a box offers days, and by how many seconds it steps: { min, max, step }, null for what is not said.
export function boxLimits(said, field, now = Date.now()) {
  const kind = boxKind(said, field)
  const [min, max] = [said.min, said.max].map((limit) => limitDay(limit, now) || null)
  if (kind !== 'time' && kind !== 'datetime-local') {
    return { min, max, step: null }
  }
  const at = (limit, clock) => (limit && kind !== 'time' ? `${limit}T${clock}` : null)
  return { min: at(min, '00:00'), max: at(max, '23:59:59'), step: (said.rounding * 60) || (said.showsSeconds ? 1 : 60) }
}

// The field with the other end of a stretch of time (widget="daterange"): { name, isStart }, where isStart says that the other
// one is the start of it; null where the view names none.
export function otherDateOf(attrs) {
  if (attrs.widget !== 'daterange') {
    return null
  }
  const said = optionsOf(attrs)
  const name = said.start_date_field || said.end_date_field
  return typeof name === 'string' && name !== attrs.name ? { name, isStart: name === said.start_date_field } : null
}

// Whether the end of a stretch of time is before its start, of both only what is shown: two moments of one day are the same
// where only days are. Not where one of them is empty, not known here or of another type.
function isTurnedRound(attrs, field, values) {
  const said = dateOptions(attrs)
  const other = otherDateOf(attrs)
  const isExact = ['datetime-local', 'time'].includes(boxKind(said, field))
  const shown = (value) => (isExact ? value.slice(0, said.showsSeconds ? 19 : 16) : dayOf(value, field).slice(0, LETTERS[said.pickedBy]))
  const ends = other ? [values[field.name], values[other.name]] : []
  if (!ends.length || !ends.every((value) => dayOf(value, field))) {
    return false
  }
  const [own, beside] = ends.map(shown)
  return other.isStart ? own < beside : beside < own
}

// Both ends of a stretch of time as they read, the start first: { texts, hasArrow }. An end that `values` does not hold, as it is
// kept from the person, is left out.
export function rangeTexts(attrs, field, values) {
  const own = dayText(values[field.name], field, attrs)
  const other = otherDateOf(attrs)
  if (!other || values[other.name] === undefined) {
    return { texts: [own], hasArrow: false }
  }
  const beside = dayText(values[other.name], field, attrs)
  const texts = other.isStart ? [beside, own] : [own, beside]
  return { texts, hasArrow: dateOptions(attrs).alwaysRange ? texts.some(Boolean) : texts.every(Boolean) }
}

export const orderTrouble = (attrs, field, values) => (isTurnedRound(attrs, field, values) ? t('The end is before the start.') : '')

// What is wrong with the value of a field by the days its view allows, as a sentence; '' for nothing. `values` are the record's.
export function limitTrouble(attrs, field, values, now = Date.now()) {
  const said = dateOptions(attrs)
  const day = dayOf(values[field.name], field)
  const cut = (text) => text.slice(0, LETTERS[said.pickedBy]) // of a month only the month is held to the limit
  const [min, max] = [said.min, said.max].map((limit) => limitDay(limit, now))
  if (day && min && cut(day) < cut(min)) {
    return t('This may not be before {0}.', partText(min, said.pickedBy))
  }
  if (day && max && cut(day) > cut(max)) {
    return t('This may not be after {0}.', partText(max, said.pickedBy))
  }
  return ''
}

// Everything that is wrong with it, the first thing first.
export const dateTrouble = (attrs, field, values, now = Date.now()) => limitTrouble(attrs, field, values, now) || orderTrouble(attrs, field, values)

// Whether a value is of a day after today.
export const isLater = (value, field, now = Date.now()) => dayOf(value, field) > dayNow(now)
