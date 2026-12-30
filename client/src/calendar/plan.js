// What a Gantt chart works out about records that wait for each other, with no screen and no server: which of them move
// along when one is moved, what is late and what that pushes back, where a project then ends and what decides that. Times
// are faces (timeline.js). A record is a node here: { id, record, start, stop, whole, done, before, next }, `before` the ids
// it waits for and `next` those that wait for it; `start` is null for one without dates, which neither moves nor carries on.
import { t } from '../shared/texts.js'
import { DAY, HOUR, MINUTE, dayOf, dayText, timeText, timesOf } from './timeline.js'

const QUARTER = 15 * MINUTE

// Whether a record is done: its field for that has a value, or its progress is full. A view that names neither cannot say
// so (knowsDone), and then nothing in it counts as late.
export const knowsDone = (parts) => Boolean(parts.done || parts.progress)
export const isDone = (record, parts) => Boolean(parts.done && record[parts.done]) || (Boolean(parts.progress) && Number(record[parts.progress]) >= 100)

export function nodeOf(record, parts) {
  const span = timesOf(record, parts, false)
  return { id: record.id, record, start: span ? span.start : null, stop: span ? span.stop : null, whole: Boolean(span && span.whole), done: isDone(record, parts), before: record[parts.before] || [], next: record[parts.after] || [] }
}

// Those of `ids` that are here, have dates and are not done: a record that is done moves no more and holds up nobody.
const openOnes = (nodes, ids) => ids.map((id) => nodes.get(id)).filter((node) => node && !node.done && node.start !== null)

// `ids` and all that waits for them, each after everything it waits for among them. One that waits for itself in a round
// is left out: nobody could say which of a round comes first.
function inOrder(nodes, ids) {
  const reached = new Map(openOnes(nodes, ids).map((node) => [node.id, node]))
  const queue = [...reached.values()]
  while (queue.length) {
    for (const node of openOnes(nodes, queue.pop().next)) {
      if (!reached.has(node.id)) {
        reached.set(node.id, node)
        queue.push(node)
      }
    }
  }
  const waits = new Map([...reached.values()].map((node) => [node.id, new Set(node.before.filter((id) => reached.has(id))).size]))
  const free = [...reached.values()].filter((node) => !waits.get(node.id))
  const out = []
  while (free.length) {
    const node = free.pop()
    out.push(node)
    for (const next of new Set(node.next)) {
      if (waits.has(next)) {
        waits.set(next, waits.get(next) - 1)
        if (!waits.get(next)) {
          free.push(reached.get(next))
        }
      }
    }
  }
  return out
}

// The moment before which a record cannot begin: when the last of what it waits for ends. Where it begins too early already
// it may stay, but goes no earlier. -Infinity when it waits for nothing.
export function earliestOf(nodes, id) {
  const node = nodes.get(id)
  const ends = node ? openOnes(nodes, node.before).map((one) => one.stop) : []
  return ends.length ? Math.min(Math.max(...ends), node.start) : -Infinity
}

// What waits for `id` moves as its end does, each keeping its gap, and what waits for that in turn; earlier no further than
// to where something else it waits for ends. `to` is where the record itself goes: { start, stop }. Gives
// [{ id, start, stop }] without the record itself.
export function carriedBy(nodes, id, to) {
  const by = new Map([[id, to.stop - nodes.get(id).stop]])
  const out = []
  if (!by.get(id) || nodes.get(id).done) {
    return out
  }
  for (const node of inOrder(nodes, nodes.get(id).next)) {
    if (node.id === id) {
      continue
    }
    const before = openOnes(nodes, node.before)
    const shift = Math.max(
      ...node.before.filter((one) => by.has(one)).map((one) => by.get(one)),
      ...before.filter((one) => !by.has(one.id)).map((one) => Math.min(0, one.stop - node.start)),
    )
    by.set(node.id, shift)
    if (shift) {
      out.push({ id: node.id, start: node.start + shift, stop: node.stop + shift })
    }
  }
  return out
}

// How much later something is when it cannot be at `from` but only at `to` or after: whole days, so that it keeps its hour
// of the day, or quarters of an hour within one day.
export function delayFrom(from, to, whole) {
  const step = !whole && dayOf(from) === dayOf(to) ? QUARTER : DAY
  return Math.max(0, Math.ceil((to - from) / step)) * step
}

// Where everything goes that is late now, and what waits for it. One that is under way ends now at the earliest and is that
// much longer; one that still waits for something cannot have begun, so all of it moves behind that. What waits for a
// moved one keeps its gap. review: weekends and working hours count as any other time here. Gives a Map of id -> { id, start, stop }, only of what moves.
export function forecast(nodes, now) {
  const out = new Map()
  for (const node of inOrder(nodes, [...nodes.keys()])) {
    const before = openOnes(nodes, node.before)
    if (!before.length) {
      const late = delayFrom(node.stop, now, node.whole)
      if (late) {
        out.set(node.id, { id: node.id, start: node.start, stop: node.stop + late })
      }
      continue
    }
    const ends = before.map((one) => (out.get(one.id) || one).stop)
    const carried = before.map((one, at) => ends[at] - one.stop)
    const blocked = node.start < now ? delayFrom(node.start, Math.max(...ends), node.whole) : 0
    const shift = Math.max(blocked, ...carried)
    if (shift) {
      out.set(node.id, { id: node.id, start: node.start + shift, stop: node.stop + shift })
    }
  }
  return out
}

// ---- what is said of it --------------------------------------------------------------------

const days = (count, one, many) => (count === 1 ? one : t(many, count))
// The last day of something that ends at `stop`: until midnight is not the day after.
const lastDay = (stop) => dayOf(stop - 1)

// How late something is that was to end at `stop`: "3 days late".
export function lateText(stop, now) {
  const count = (dayOf(now) - lastDay(stop)) / DAY
  if (count > 0) {
    return days(count, t('1 day late'), '{0} days late')
  }
  const hours = Math.floor((now - stop) / HOUR)
  return hours > 0 ? days(hours, t('1 hour late'), '{0} hours late') : t('Late')
}

// How far an end moved from `from` to `to`: "3 days later", "1 day earlier", "2 hours later"; '' when it did not.
export function movedText(from, to) {
  const count = Math.round((lastDay(to) - lastDay(from)) / DAY)
  if (count) {
    return count > 0 ? days(count, t('1 day later'), '{0} days later') : days(-count, t('1 day earlier'), '{0} days earlier')
  }
  const hours = Math.round((to - from) / HOUR)
  if (hours) {
    return hours > 0 ? days(hours, t('1 hour later'), '{0} hours later') : days(-hours, t('1 hour earlier'), '{0} hours earlier')
  }
  return ''
}

// What is wrong with a record: { kind, text, short }, or null when all is well; `short` stands on its bar, `text` where there is room. 'late': its end has passed; 'unbegun': it
// should have begun, and what it waits for is not done; 'pushed': it will be late because of what it waits for. `to`: where
// the forecast puts it.
export function troubleOf(event, to, now) {
  if (event.stop < now) {
    const text = lateText(event.stop, now)
    return { kind: 'late', text, short: text }
  }
  if (!to) {
    return null
  }
  const short = movedText(event.stop, to.stop)
  return event.start < now ? { kind: 'unbegun', text: t('Should have begun {0}', dayText(event.start)), short } : { kind: 'pushed', text: t('Will end {0}', short), short }
}

// The class that colours what is wrong: red for what is late itself, amber for what is behind because of others.
export const toneOf = (trouble) => (trouble.kind === 'late' ? 'is-late' : 'is-behind')

// Two ends as they are told beside each other: by their days, and by the clock too when it is one day.
export const endTexts = (...stops) => stops.map((stop) => `${dayText(lastDay(stop))}${stops.every((one) => lastDay(one) === lastDay(stops[0])) && stops.some((one) => one !== stops[0]) ? ` ${timeText(stop)}` : ''}`)

// ---- the whole a record is part of ---------------------------------------------------------

// What the moves do to the ends of the wholes. `wholes`: id -> { id, name, stop }, the ends as they are; `wholeOf(node)` gives
// the id of a node's. Gives [{ id, name, stop, to }] of every whole a moved record is part of, those that end later first.
export function endsAfter(wholes, nodes, moves, wholeOf) {
  const out = new Map()
  for (const move of moves.values()) {
    const whole = wholes.get(wholeOf(nodes.get(move.id)))
    if (whole) {
      const now = out.get(whole.id) || { ...whole, to: whole.stop }
      out.set(whole.id, { ...now, to: Math.max(now.to, move.stop) })
    }
  }
  return [...out.values()].sort((one, other) => other.to - other.stop - (one.to - one.stop) || one.name.localeCompare(other.name))
}

// The chain that decides when the last one ends: what it waits for that ends last, and so on back. Gives the ids, the last first.
export function chainTo(nodes, id) {
  const out = []
  let node = nodes.get(id)
  while (node && !out.includes(node.id)) {
    out.push(node.id)
    const [last] = node.before.map((one) => nodes.get(one)).filter((one) => one && one.stop !== null).sort((one, other) => other.stop - one.stop)
    node = last
  }
  return out
}
