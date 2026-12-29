// Groups and days in words, in the language chosen: "December 2026", "Tomorrow", "3 days ago".
import { session } from '../server/api.js'
import { formatValue } from './format.js'
import { faceOf, faceOfValue, formatDate, formatMomentFace } from '../server/moments.js'
import { t } from './texts.js'

// The Thursday of a day's week: the year that one is in is the year the week is counted in.
function thursdayOf(day) {
  const thursday = new Date(day)
  thursday.setUTCDate(day.getUTCDate() + 3 - ((day.getUTCDay() + 6) % 7))
  return thursday
}

// The number of the week a day is in, as the calendar standard (ISO 8601) counts them.
export function weekOf(day) {
  const thursday = thursdayOf(day)
  const first = new Date(Date.UTC(thursday.getUTCFullYear(), 0, 4))
  return 1 + Math.round((((thursday - first) / 86400000) - 3 + ((first.getUTCDay() + 6) % 7)) / 7)
}

// What a group of records is called: the linked record's name, the choice's label, or the part of
// the calendar a date was grouped by ("December 2026", "Q4 2026", "W50 2026"). '' for no value.
export function formatGroup(key, field, by = '') {
  if (key === null || key === undefined || (key === false && field.type !== 'boolean') || key === '') {
    return ''
  }
  if (Array.isArray(key)) {
    return key[1] || `#${key[0]}`
  }
  if (field.type === 'boolean') {
    return key ? t('Yes') : t('No')
  }
  if (by === 'hour') {
    return formatMomentFace(String(key))
  }
  if (!by || by === 'day') {
    return formatValue(by ? String(key).slice(0, 10) : key, by ? { ...field, type: 'date' } : field)
  }
  const day = new Date(`${String(key).slice(0, 10)}T00:00:00Z`)
  const year = day.getUTCFullYear()
  if (by === 'month') {
    return new Intl.DateTimeFormat(session.lang || 'en', { month: 'long', year: 'numeric', timeZone: 'UTC' }).format(day)
  }
  if (by === 'quarter') {
    return `Q${Math.floor(day.getUTCMonth() / 3) + 1} ${year}`
  }
  return by === 'week' ? `W${weekOf(day)} ${thursdayOf(day).getUTCFullYear()}` : String(year)
}

const valueDay = (value) => new Date(faceOfValue(value)).toISOString().slice(0, 10)
// How far away a day is, in words: { text: "Tomorrow", late, soon }. '' for no date.
export function remaining(value, now = Date.now()) {
  if (!value) {
    return { text: '', late: false, soon: false }
  }
  const dayOf = (face) => Math.floor(face / 86400000)
  const days = dayOf(faceOfValue(value)) - dayOf(faceOf(now))
  const near = { '-1': t('Yesterday'), 0: t('Today'), 1: t('Tomorrow') }[days]
  const text = near || (Math.abs(days) >= 100 ? formatDate(valueDay(value)) : days > 0 ? t('In {0} days', days) : t('{0} days ago', -days))
  return { text, late: days < 0, soon: days === 0 }
}
