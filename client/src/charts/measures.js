// What charts and pivot tables share, with no screen and no server: the numbers a model can be
// measured by, the fields its records can be grouped by, and the conditions that find the
// records of one group again.
import { inGroup } from '../shared/domain.js'
import { digitsOf, formatValue, isNumber } from '../shared/format.js'
import { formatNumber } from '../server/moments.js'
import { holds } from '../views/pyexpr.js'
import { t } from '../shared/texts.js'
import { formatGroup } from '../shared/words.js'
import { findAll } from '../views/xml.js'

export const COUNT = '__count'
const NO_MEASURE = ['id', 'sequence', 'color'] // whole numbers that say nothing when added up
const GROUPS = ['char', 'boolean', 'selection', 'many2one', 'many2many', 'integer', 'date', 'datetime']
const PARTS = ['year', 'quarter', 'month', 'week', 'day']

// The parts of the calendar a date can be grouped by; none for other fields.
export function partsOf(field) {
  return field.type === 'date' ? PARTS : field.type === 'datetime' ? [...PARTS, 'hour'] : []
}
export const partName = (by) => ({ year: t('Year'), quarter: t('Quarter'), month: t('Month'), week: t('Week'), day: t('Day'), hour: t('Hour') })[by] || ''

const byLabel = (one, other) => one.label.localeCompare(other.label)

// What the records can be measured by: how many there are, and the sum of each number kept.
// `hidden`: fields the view keeps out of the menus.
export function measuresOf(fields, hidden = []) {
  const numbers = Object.values(fields).filter((field) => isNumber(field) && field.sortable && !NO_MEASURE.includes(field.name) && !hidden.includes(field.name))
  return [{ name: COUNT, label: t('Count'), field: null }, ...numbers.map((field) => ({ name: field.name, label: field.label, field })).sort(byLabel)]
}

// The fields the records can be grouped by. One who works in a single company is not offered
// the company: that there could be others is not theirs to know (`companies`: how many they have).
export function dimensionsOf(fields, companies, hidden = []) {
  return Object.values(fields)
    .filter((field) => GROUPS.includes(field.type) && field.sortable && !NO_MEASURE.includes(field.name) && !hidden.includes(field.name))
    .filter((field) => field.model !== 'res.company' || companies > 1)
    .map((field) => ({ name: field.name, label: field.label, field, parts: partsOf(field) }))
    .sort(byLabel)
}

// One grouping from its text ("date_order:month"), or null where the model has no such field to group by.
export function dimensionFrom(text, fields) {
  const [name, part = ''] = String(text || '').split(':')
  const field = Object.hasOwn(fields, name) ? fields[name] : null
  if (!field || !(GROUPS.includes(field.type) || isNumber(field)) || !field.sortable) {
    return null
  }
  const parts = partsOf(field)
  const by = parts.length ? (parts.includes(part) ? part : 'month') : ''
  return { name, by, field, text: by ? `${name}:${by}` : name, label: by ? `${field.label}: ${partName(by)}` : field.label }
}

// What a graph or pivot view says: { measures, groups: [{ text, type }], hidden, attrs }. `names`
// is what its conditions may name (uid, context ...).
export function measureParts(arch, fields, names = {}) {
  const out = { measures: [], groups: [], hidden: [], attrs: (arch && arch.attrs) || {} }
  for (const node of arch ? findAll(arch, 'field') : []) {
    const { name, type, interval, invisible } = node.attrs
    if (!Object.hasOwn(fields, name)) {
      continue
    }
    if (holds(invisible, names)) {
      out.hidden.push(name)
    } else if (type === 'measure' || (!type && isNumber(fields[name]))) {
      out.measures.push(name)
    } else {
      const one = dimensionFrom(interval ? `${name}:${interval}` : name, fields)
      if (one) {
        out.groups.push({ text: one.text, type: type || '' })
      }
    }
  }
  return out
}

// The total a measure asks the server for, and how its numbers read.
export const totalOf = (measure) => (measure.name === COUNT ? COUNT : `${measure.name}:sum`)
// `measure.currency`: how the one currency all records measured are in is written, where that is known (totals.js).
export const digitsOfMeasure = (measure) => (measure.field ? digitsOf(measure.field, measure.currency) : 0)
export const showMeasure = (measure, value) => (value === null || value === undefined ? '' : measure.field ? formatValue(value, measure.field, 'second', measure.currency) : formatNumber(value))

// One group of an answer: its value, a text that tells it from the others, and what it is called.
export function groupOf(cell, dimension) {
  const value = Array.isArray(cell) ? cell[0] : cell
  const none = value === null || value === undefined || (value === false && dimension.field.type !== 'boolean')
  return { value: none ? null : value, key: none ? '' : String(value), label: formatGroup(cell, dimension.field, dimension.by) || t('None') }
}

export const conditionOf = (dimension, value) => inGroup(dimension.name, value, dimension.by, dimension.field.type)

// Every group between the first and the last of a date, so that a month with nothing in it shows
// as nothing and not as no month. `values` are the starts the server gave, in order.
export function fillDates(values, by, most = 1000) {
  if (values.length < 2) {
    return values
  }
  const out = []
  const at = new Date(`${values[0].replace(' ', 'T').slice(0, 19)}${values[0].length > 10 ? '' : 'T00:00:00'}Z`)
  const long = values[0].length > 10
  const text = () => (long ? at.toISOString().slice(0, 19).replace('T', ' ') : at.toISOString().slice(0, 10))
  const last = values[values.length - 1]
  while (text() <= last) {
    out.push(text())
    if (out.length > most) {
      return values // too long a time: only those with something in them
    }
    if (by === 'hour') {
      at.setUTCHours(at.getUTCHours() + 1)
    } else if (by === 'day' || by === 'week') {
      at.setUTCDate(at.getUTCDate() + (by === 'day' ? 1 : 7))
    } else {
      at.setUTCMonth(at.getUTCMonth() + { month: 1, quarter: 3, year: 12 }[by])
    }
  }
  return out
}
