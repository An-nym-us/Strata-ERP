// Search conditions, written as Odoo and the server write them: a list where
// conditions side by side must all hold, and '|', '&', '!' stand before what
// they apply to.
import { faceOf, toServerText, valueOfFace } from '../server/moments.js'

// The lists among these that hold something. A condition is always a list: anything else
// (a number, a text, an object) is refused rather than read letter by letter.
function lists(domains) {
  return domains.filter((domain) => {
    if (domain === undefined || domain === null) {
      return false
    }
    if (!Array.isArray(domain)) {
      throw new Error(`a search condition is a list, not a ${typeof domain}`)
    }
    return domain.length > 0
  })
}

// The same conditions as one expression, with every "and" written out, so it
// can be put after a '|' or a '!'.
export function single(domain) {
  if (lists([domain]).length === 0) {
    return []
  }
  // How many whole expressions the list holds: an operator needs one more.
  let expressions = 0
  let wanted = 0
  for (const item of domain) {
    if (item === '|' || item === '&') {
      wanted += 1
    } else if (item !== '!') {
      if (wanted > 0) {
        wanted -= 1
      } else {
        expressions += 1
      }
    }
  }
  return [...Array(Math.max(0, expressions - 1)).fill('&'), ...domain]
}

// Records that meet every one of these.
export function and(...domains) {
  return lists(domains).flat()
}

// Records that meet at least one of these.
export function or(...domains) {
  const parts = lists(domains).map(single)
  if (parts.length === 0) {
    return []
  }
  return [...Array(parts.length - 1).fill('|'), ...parts.flat()]
}

// What the search box asks: the text in any of these fields.
export function textSearch(text, fieldNames) {
  const wanted = text.trim()
  if (!wanted || fieldNames.length === 0) {
    return []
  }
  return or(...fieldNames.map((name) => [[name, 'ilike', wanted]]))
}

const UNIT = { d: 1, w: 7 }

// `months` later, on the same day or the last one that month has: a month after 31 January is 28 February.
function addMonths(wall, months) {
  const day = wall.getUTCDate()
  wall.setUTCDate(1)
  wall.setUTCMonth(wall.getUTCMonth() + months)
  const last = new Date(Date.UTC(wall.getUTCFullYear(), wall.getUTCMonth() + 1, 0)).getUTCDate()
  wall.setUTCDate(Math.min(day, last))
}

// Sets a part of the clock: '=1d' the first of the month, '=1m' January, '=monday' the Monday of the week.
function setPart(wall, part) {
  const [, count, unit] = /^(\d+)([dm])$/u.exec(part) || []
  if (part === 'monday') {
    wall.setUTCDate(wall.getUTCDate() - ((wall.getUTCDay() + 6) % 7))
  } else if (unit === 'd') {
    wall.setUTCDate(Number(count))
  } else {
    addMonths(wall, Number(count) - 1 - wall.getUTCMonth())
  }
}

// 'today', 'now', 'today +7d', 'now -2H', 'today =1d -1m' (when last month began): the moments Odoo 19 lets a condition
// name, worked out on the person's clock, one step after the other. Anything else is null, and so is what ends in a year
// that is not written with four digits.
export function relativeMoment(text, type, now = Date.now()) {
  const match = /^(today|now)((?:\s*(?:[+-]\s*\d+[HdwmyM]|=\d+[dm]|=monday))*)$/u.exec(String(text))
  if (!match) {
    return null
  }
  if (text === 'now' && type === 'datetime') {
    return toServerText(now) // not by the clock on the wall, which shows an hour twice when it is set back
  }
  const wall = new Date(faceOf(now)) // its UTC parts are what the person's clock shows
  if (match[1] === 'today') {
    wall.setUTCHours(0, 0, 0, 0)
  }
  for (const [, sign, count, unit, part] of match[2].matchAll(/([+-])\s*(\d+)([HdwmyM])|=(\w+)/gu)) {
    const by = (sign === '-' ? -1 : 1) * Number(count)
    if (part) {
      setPart(wall, part)
    } else if (unit === 'H') {
      wall.setUTCHours(wall.getUTCHours() + by)
    } else if (unit === 'M') {
      wall.setUTCMinutes(wall.getUTCMinutes() + by)
    } else if (unit === 'm' || unit === 'y') {
      addMonths(wall, unit === 'm' ? by : 12 * by)
    } else {
      wall.setUTCDate(wall.getUTCDate() + (by * UNIT[unit]))
    }
  }
  const year = wall.getUTCFullYear()
  return year >= 1000 && year <= 9999 ? valueOfFace(wall.getTime(), type) : null
}

// Conditions with the moments they name ('today') worked out. `kindOf` says what a condition is asked of: 'date', 'datetime',
// or '' where its value is to stay as it is.
function withMoments(domain, kindOf, now) {
  return domain.map((item) => {
    const kind = Array.isArray(item) && item.length === 3 ? kindOf(item) : ''
    const moment = kind ? relativeMoment(item[2], kind, now) : null
    return moment === null ? item : [item[0], item[1], moment]
  })
}

const MOMENTS = ['date', 'datetime']
const COMPARING = ['=', '!=', '<', '<=', '>', '>=']

// The same for the fields that are dates.
export const dated = (domain, fields, now) => withMoments(domain, ([name]) => (Object.hasOwn(fields, name) && MOMENTS.includes(fields[name].type) ? fields[name].type : ''), now)

// The same where the fields are not at hand, as those of the records a link leads to: a text that is compared is taken for
// the day it names. The server reads a day for a field that holds moments too, as midnight in UTC, but no moment for one that
// holds days.
export const datedAsDays = (domain) => withMoments(domain, ([, operator]) => (COMPARING.includes(operator) ? 'date' : ''))

// The conditions of one group of a grouping: `value` as the server gave it, `by` the part of a
// date grouped by ('month'), whose value is when it starts. For a moment (`type` datetime) that is
// on the person's clock, and the limits are the moments that are so there.
export function inGroup(name, value, by = '', type = 'date') {
  if (value === null || value === undefined || value === false) {
    return [[name, '=', false]]
  }
  if (!by) {
    return [[name, '=', value]]
  }
  const start = new Date(`${String(value).slice(0, 10)}T${String(value).slice(11, 19) || '00:00:00'}Z`)
  const end = new Date(start)
  if (by === 'hour') {
    end.setUTCHours(end.getUTCHours() + 1)
  } else if (by === 'day' || by === 'week') {
    end.setUTCDate(end.getUTCDate() + (by === 'day' ? 1 : 7))
  } else {
    end.setUTCMonth(end.getUTCMonth() + { month: 1, quarter: 3, year: 12 }[by])
  }
  return [[name, '>=', valueOfFace(start.getTime(), type)], [name, '<', valueOfFace(end.getTime(), type)]]
}
