// How dates, times and numbers read for the person logged in: the formats their company
// has, or the ones they chose for themselves, and the clock of their browser unless they chose
// a time zone. The server keeps every moment in UTC, to the second, as "2026-12-31 20:05:37".

export const pad = (number, width = 2) => String(number).padStart(width, '0')

// What is in force: set from what the server says of the person (store.js), read by everything here.
const shows = { date: 'mdy', time: '12', number: 'comma_dot', tz: '' }

export function setFormats(settings) {
  const said = settings || {}
  shows.date = said.date_format || 'mdy'
  shows.time = said.time_format || '12'
  shows.number = said.number_format || 'comma_dot'
  shows.tz = said.tz || ''
}

// The marks a number format puts between thousands and before the decimals.
const MARKS = { comma_dot: [',', '.'], dot_comma: ['.', ','], space_comma: ['\u00a0', ','], apostrophe_dot: ["'", '.'] }

// How the person writes days and numbers, as an import asks for it: { dates: 'iso' | 'dmy' | 'mdy', decimal: '.' | ',' }.
export const usualWays = () => ({ dates: shows.date.slice(0, 3), decimal: (MARKS[shows.number] || MARKS.comma_dot)[1] })

// A number with `digits` decimals, its thousands set apart: 1234567.5 -> "1,234,567.50".
export function formatNumber(value, digits = 0) {
  const [group, point] = MARKS[shows.number] || MARKS.comma_dot
  const [whole, decimals] = Math.abs(Number(value)).toFixed(digits).split('.')
  const grouped = whole.replace(/\B(?=(\d{3})+(?!\d))/gu, group)
  const negative = Number(value) < 0 && Number(whole + (decimals || '')) !== 0
  return (negative ? '-' : '') + grouped + (decimals ? point + decimals : '')
}

// A day, "2026-12-31", as the person reads dates. What is no such text is given back as it is.
export function formatDate(value) {
  const found = /^(\d{4})-(\d{2})-(\d{2})/u.exec(String(value))
  if (!found) {
    return String(value)
  }
  const [, year, month, day] = found
  switch (shows.date) {
    case 'dmy':
      return `${day}/${month}/${year}`
    case 'dmy_dot':
      return `${day}.${month}.${year}`
    case 'iso':
      return `${year}-${month}-${day}`
    default:
      return `${month}/${day}/${year}`
  }
}

// The UTC moment a server text names, in milliseconds; NaN when it names none.
function utcOf(text) {
  const found = /^(\d{4})-(\d{2})-(\d{2})[ T](\d{2}):(\d{2})(?::(\d{2}))?/u.exec(String(text))
  return found ? Date.UTC(Number(found[1]), Number(found[2]) - 1, Number(found[3]), Number(found[4]), Number(found[5]), Number(found[6] || 0)) : NaN
}

// The time zone days are counted in for this person, by its name: theirs, or the browser's.
export function zoneName() {
  const zone = shows.tz || new Intl.DateTimeFormat().resolvedOptions().timeZone || 'UTC'
  return zone === 'Etc/Unknown' ? 'UTC' : zone
}

const zones = new Map()
// What reads a moment on the clock of a time zone; null for a zone the browser does not know.
function clockOf(zone) {
  if (!zones.has(zone)) {
    let clock = null
    try {
      clock = new Intl.DateTimeFormat('en-US', { timeZone: zone, hourCycle: 'h23', year: 'numeric', month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit', second: '2-digit' })
    } catch {
      // a name that is no time zone: the browser's own clock stands in
    }
    zones.set(zone, clock)
  }
  return zones.get(zone)
}

// A moment as the clock on the wall shows it where the person is: { year, month, day, hour, minute, second }.
export function wallOf(millis, zone = shows.tz) {
  const clock = zone ? clockOf(zone) : null
  if (!clock) {
    const local = new Date(millis)
    return { year: local.getFullYear(), month: local.getMonth() + 1, day: local.getDate(), hour: local.getHours(), minute: local.getMinutes(), second: local.getSeconds() }
  }
  const wall = {}
  for (const part of clock.formatToParts(new Date(millis))) {
    if (part.type !== 'literal') {
      wall[part.type] = Number(part.value)
    }
  }
  return wall
}

const DAY = 86400000 // milliseconds

// The moment at which the wall clock shows that reading. In the hour a clock is set back the
// reading comes twice: the first of the two is taken. In the hour it skips, the moment after: a day whose midnight is
// skipped begins at one.
export function momentOf(wall, zone = shows.tz) {
  if (!zone || !clockOf(zone)) {
    return new Date(wall.year, wall.month - 1, wall.day, wall.hour, wall.minute, wall.second || 0).getTime()
  }
  const asUtc = (reading) => Date.UTC(reading.year, reading.month - 1, reading.day, reading.hour, reading.minute, reading.second || 0)
  const wanted = asUtc(wall)
  // How far the zone is from UTC a day before and a day after: a change of the clock lies between the two, if there is one.
  const [first, second] = [wanted - DAY, wanted + DAY].map((near) => wanted - (asUtc(wallOf(near, zone)) - near))
  const isWanted = (moment) => asUtc(wallOf(moment, zone)) === wanted
  return !isWanted(first) && isWanted(second) ? second : first
}

// How exact a time is shown: to the second unless the view says less ('minute', 'hour', 'day').
function clockText(wall, precision) {
  if (precision === 'day') {
    return ''
  }
  const exact = precision !== 'minute' && precision !== 'hour'
  const minutes = precision === 'hour' ? '00' : pad(wall.minute)
  const tail = `:${minutes}${exact ? `:${pad(wall.second)}` : ''}`
  if (shows.time === '24') {
    return `${pad(wall.hour)}${tail}`
  }
  return `${pad(wall.hour % 12 || 12)}${tail} ${wall.hour < 12 ? 'AM' : 'PM'}`
}

// A time of day on the person's clock, to the minute.
export const shownTime = (hour, minute) => clockText({ hour, minute, second: 0 }, 'minute')

// A moment the server sent, as the person reads it: their date format, their clock, their time zone.
export function formatMoment(value, precision = 'second') {
  const millis = utcOf(value)
  if (Number.isNaN(millis)) {
    return String(value)
  }
  const wall = wallOf(millis)
  const time = clockText(wall, precision)
  return formatDate(`${pad(wall.year, 4)}-${pad(wall.month)}-${pad(wall.day)}`) + (time ? ` ${time}` : '')
}

// The same for a text that is on the person's clock already, as the hours the server grouped by are.
export function formatMomentFace(text) {
  return `${formatDate(text)} ${shownTime(Number(text.slice(11, 13)), 0)}`
}

// A moment the server sent, as the browser's date-and-time box takes it: "2026-12-31T14:05:37", on the person's clock.
export function toBox(value) {
  const millis = utcOf(value)
  if (Number.isNaN(millis)) {
    return ''
  }
  const wall = wallOf(millis)
  return `${pad(wall.year, 4)}-${pad(wall.month)}-${pad(wall.day)}T${pad(wall.hour)}:${pad(wall.minute)}:${pad(wall.second)}`
}

// A moment as the server takes it: UTC, to the second.
export function toServerText(millis) {
  return new Date(millis).toISOString().slice(0, 19).replace('T', ' ')
}

// What the box holds, as the server takes it: UTC, to the second. Null for an empty or unreadable box.
export function fromBox(text) {
  const found = /^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2})(?::(\d{2}))?/u.exec(String(text || ''))
  if (!found) {
    return null
  }
  return toServerText(momentOf({ year: Number(found[1]), month: Number(found[2]), day: Number(found[3]), hour: Number(found[4]), minute: Number(found[5]), second: Number(found[6] || 0) }))
}

// The last second of a day the person chose ("2026-12-31") where they are, as the server takes a moment: UTC, to the second.
export function endOfDay(day) {
  const found = /^(\d{4})-(\d{2})-(\d{2})$/u.exec(String(day || ''))
  if (!found) {
    return ''
  }
  return toServerText(momentOf({ year: Number(found[1]), month: Number(found[2]), day: Number(found[3]), hour: 23, minute: 59, second: 59 }))
}

// A moment's place on the person's clock as one number, and back. Boards, calendars and bars count
// in these: a day is always 24 hours of them, whatever the clocks did that night.
export function faceOf(millis) {
  const wall = wallOf(millis)
  return Date.UTC(wall.year, wall.month - 1, wall.day, wall.hour, wall.minute, wall.second)
}
export function fromFace(face) {
  const at = new Date(face)
  return momentOf({ year: at.getUTCFullYear(), month: at.getUTCMonth() + 1, day: at.getUTCDate(), hour: at.getUTCHours(), minute: at.getUTCMinutes(), second: at.getUTCSeconds() })
}
// The same for a field's value, a day ("2026-12-31", which has no clock) or a moment.
export function faceOfValue(value) {
  const text = String(value)
  return text.length <= 10 ? Date.parse(`${text}T00:00:00Z`) : faceOf(utcOf(text))
}
export function valueOfFace(face, type) {
  return type === 'date' ? new Date(face).toISOString().slice(0, 10) : toServerText(fromFace(face))
}
