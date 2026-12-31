// How a field's value reads in a list or a read-only form, and what a form
// sends back when it saves.
import { formatDate, formatMoment, formatNumber } from '../server/moments.js'

export function isMany(field) {
  return field.type === 'one2many' || field.type === 'many2many'
}

// Whether a value leaves nothing to show. No is said by leaving it out.
export const saysNothing = (value) => value === null || value === undefined || value === '' || value === false || (Array.isArray(value) && !value.length)

export function isNumber(field) {
  return field.type === 'integer' || field.type === 'float' || field.type === 'monetary'
}

// How many decimals a number field is shown with: an amount of money as many as its currency has, where that is known.
export function digitsOf(field, currency = null) {
  return currency ? currency.digits : field.type === 'integer' ? 0 : Number.isInteger(field.digits) ? field.digits : 2
}

// In a page read from the right the parts of an amount would change places: marks no one sees keep it together as it is written.
const keptTogether = (text) => (globalThis.document?.documentElement?.dir === 'rtl' ? `\u2066${text}\u2069` : text)

// An amount of money as everything on the screen writes it: with the sign of its currency on the side and the decimals that one
// has ({ sign, after, digits }, money.js), and as a bare number of `digits` decimals where the currency is not known.
export function amountText(value, currency, digits = 2) {
  const number = formatNumber(value, currency ? currency.digits : digits)
  return currency ? keptTogether(currency.after ? `${number}\u00a0${currency.sign}` : `${currency.sign}\u00a0${number}`) : number
}

// Of a number kept with many decimals, those that say something, and never less than two: 5.0000 reads 5.00, 0.1250 reads 0.125.
function neededDigits(value, digits) {
  let needed = digits
  while (needed > 2 && Number(Number(value).toFixed(needed - 1)) === Number(Number(value).toFixed(digits))) {
    needed -= 1
  }
  return needed
}

// How exact a view wants a moment shown: precision="minute" on the field (second, minute, hour,
// day), or Odoo's options (show_seconds, show_time). To the second where the view says nothing.
export function precisionOf(attrs) {
  const said = attrs || {}
  if (['second', 'minute', 'hour', 'day'].includes(said.precision)) {
    return said.precision
  }
  const options = String(said.options || '')
  if (/['"]show_time['"]\s*:\s*(false|False|0)/u.test(options)) {
    return 'day'
  }
  return /['"]show_seconds['"]\s*:\s*(false|False|0)/u.test(options) ? 'minute' : 'second'
}

// The files of a field that holds files, and of any other how many records it has.
function manyText(value, field) {
  if (field.file) {
    return (value || []).map((file) => file.name).join(', ')
  }
  return Array.isArray(value) ? `${value.length} record${value.length === 1 ? '' : 's'}` : ''
}

const numbered = (value) => value.name || `#${value.id}`

// How a value that says something reads, by the type of its field; any other type as it is written.
const READS = new Map(Object.entries({
  boolean: (value) => (value ? 'Yes' : 'No'),
  float: (value, field) => formatNumber(value, neededDigits(value, digitsOf(field))),
  monetary: (value, field, precision, currency) => amountText(value, currency, digitsOf(field)),
  integer: (value) => formatNumber(value, 0),
  selection: (value, field) => {
    const choice = (field.selection || []).find((item) => item.value === value)
    return choice ? choice.label : String(value)
  },
  reference: numbered,
  many2one: (value) => (typeof value === 'object' ? numbered(value) : `#${value}`),
  one2many: manyText,
  many2many: manyText,
  datetime: (value, field, precision) => formatMoment(value, precision),
  date: (value) => formatDate(value),
}))

// `precision` is for moments alone: how exact the time is shown; `currency` for money: how it is written (currencyIn, money.js).
export function formatValue(value, field, precision = 'second', currency = null) {
  if (value === null || value === undefined || value === false) {
    return field && field.type === 'boolean' ? 'No' : ''
  }
  const read = field && READS.get(field.type)
  return read ? read(value, field, precision, currency) : String(value)
}

// Hours and minutes of a number of hours, and back: 8.5 is "8:30" (the widget "float_time"). What is typed may also be
// "8.5" or "8h30"; what is no time gives null.
export function hoursText(value) {
  if (typeof value !== 'number') {
    return ''
  }
  const minutes = Math.round(Math.abs(value) * 60)
  return `${value < 0 && minutes ? '-' : ''}${Math.floor(minutes / 60)}:${String(minutes % 60).padStart(2, '0')}`
}
export function hoursFrom(text) {
  const parts = /^\s*(-?)(\d+)(?:[:h]([0-5]?\d)?|[.,](\d+))?\s*$/u.exec(text)
  if (!parts) {
    return null
  }
  const hours = Number(parts[4] ? `${parts[2]}.${parts[4]}` : parts[2]) + (Number(parts[3] || 0) / 60)
  return parts[1] ? -hours : hours
}

// The ids in a list of records, or of files, which come with their names and kinds.
export const idsOf = (value) => (Array.isArray(value) ? value.map((one) => (one && one.id) || one) : [])

// A link to a record of any kind, as the server keeps it: "res.partner,5".
export function referenceText(value) {
  return value && typeof value === 'object' ? `${value.model},${value.id}` : value || null
}

// A value as the server takes it when writing.
export function toServer(value, field) {
  if (field.type === 'many2one') {
    return value && typeof value === 'object' ? value.id : value || null
  }
  if (field.type === 'reference') {
    return referenceText(value)
  }
  if (isNumber(field)) {
    return value === '' || value === null || value === undefined ? (field.required ? 0 : null) : Number(value)
  }
  if (field.type === 'boolean') {
    return Boolean(value)
  }
  if (value === '' || value === undefined) {
    return null
  }
  return value
}

// Whether two values of a field are the same, for "has the form changed?".
export function sameValue(left, right, field) {
  if (field.type === 'many2one') {
    const id = (value) => (value && typeof value === 'object' ? value.id : value || null)
    return id(left) === id(right)
  }
  if (field.type === 'reference') {
    return referenceText(left) === referenceText(right)
  }
  if (isMany(field)) {
    const ids = idsOf
    return ids(left).length === ids(right).length && ids(left).every((id, index) => id === ids(right)[index])
  }
  if (field.type === 'json') {
    return JSON.stringify(left ?? null) === JSON.stringify(right ?? null) // a document, compared by what it says
  }
  const empty = (value) => (value === undefined || value === '' || value === false ? null : value)
  return empty(left) === empty(right)
}
