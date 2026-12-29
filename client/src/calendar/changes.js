// What is written when a record is moved in a calendar or a Gantt chart. No screen and no server: times.js sends it.
import { valuesAsShown } from '../shared/shown-values.js'
import { exchange } from '../shared/taking-back.js'
import { valuesAt } from './timeline.js'

// The values that move a record from where it stands: a time that stays is left out, since writing it by the person's clock
// would change it (the hour that comes twice in autumn, an end before its start). `from`, `to`: { start, stop, whole }.
function valuesMoved(parts, from, to, record) {
  const stands = valuesAt(parts, from, record)
  return Object.fromEntries(Object.entries(valuesAt(parts, { whole: from.whole, ...to }, record)).filter(([name, value]) => value !== stands[name]))
}

// What times.put is given to move a record from where `node` ({ id, record, start, stop, whole }) stands: its new times and
// `more` values, and `was`, what the screen showed of its times, of whether it is done and of what it waits for. The server
// refuses all of a move where somebody changed one of these since: what is done by now, or waits no longer, is not moved.
export function changeOf({ fields, parts }, node, to, more = {}) {
  const values = { ...valuesMoved(parts, node, to, node.record), ...more }
  const held = [parts.start, parts.stop, parts.done].filter(Boolean)
  const was = valuesAsShown({ ...Object.fromEntries(held.map((name) => [name, null])), ...values }, node.record, fields)
  return { id: node.id, values, was: parts.before ? { ...was, [parts.before]: node.record[parts.before] || [] } : was }
}

// What a record is given when it goes from the row of `from` to that of `to` (null: the row of those without): in a list one
// takes the place of the other.
export const rowChange = (field, from, to) => (field.type === 'many2many' ? exchange(to ? [to] : [], from ? [from] : []) : to)
