// How a record's state is drawn: a small round mark, by what the choice's value says of it. The
// values are each app's own; these words are the ones Odoo's apps use in them.
import { holds } from '../views/pyexpr.js'

const MARKS = [
  [/cancel|refus|reject/u, { tone: 'danger', mark: '✕' }],
  [/done|paid|posted|^sale$/u, { tone: 'success', mark: '✓' }],
  [/approv|ready/u, { tone: 'ready', mark: '●' }],
  [/chang|warn/u, { tone: 'warning', mark: '!' }],
  [/wait|block/u, { tone: 'info', mark: '◔' }],
]

export function markOf(value) {
  const found = MARKS.find(([words]) => words.test(String(value || '')))
  return found ? found[1] : { tone: 'plain', mark: '' }
}

// The colours a view may name for a part of a bar (Odoo's: success, warning, danger, info, muted).
export const toneOf = (name) => ({ success: 'success', 'success-light': 'ready', warning: 'warning', danger: 'danger', info: 'info' })[name] || 'plain'

// The tone of a value drawn as a pill: what the view says of it (decoration-success="state == 'sent'", as Odoo writes it),
// else what the value's own words say.
const DECORATIONS = ['danger', 'warning', 'success', 'info']
export function pillTone(attrs, value, record) {
  const said = DECORATIONS.find((tone) => attrs[`decoration-${tone}`] && holds(attrs[`decoration-${tone}`], record || {}))
  return said || (attrs['decoration-muted'] && holds(attrs['decoration-muted'], record || {}) ? 'plain' : markOf(value && typeof value === 'object' ? value.name : value).tone)
}
