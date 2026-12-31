// The strip of numbers a view can have above its records, as it stands in its XML, with no screen and no server:
//   <tiles><tile string="Late" action="%(action_tickets)d" domain="[('late', '=', True)]" tone="danger"/></tiles>
// Each tile says how many records of an action there are and opens them. `measure="hours:avg"` shows that total in their
// place (with `widget="float_time"` as 7:30), and `of="[...]"` which share of those the tile's records are.
import { and, dated } from '../shared/domain.js'
import { amountText, hoursText } from '../shared/format.js'
import { readCurrencies } from '../shared/money.js'
import { currencyOf } from '../shared/store.js'
import { formatNumber } from '../server/moments.js'
import { written } from '../views/pyexpr.js'
import { toneOf } from '../shared/states.js'

const COUNT = '__count'

// The tiles of a view: [{ label, action: its number, domain, of: conditions or null, measure, widget, tone }].
export function tilesOf(arch, names = {}) {
  const strip = arch && arch.children.find((node) => node.tag === 'tiles')
  return (strip ? strip.children : [])
    .filter((node) => node.tag === 'tile' && Number(node.attrs.action) > 0)
    .map(({ attrs }) => ({
      label: attrs.string || '',
      action: Number(attrs.action),
      domain: written(attrs.domain, names, []),
      of: attrs.of === undefined ? null : written(attrs.of, names, []),
      measure: attrs.measure || COUNT,
      widget: attrs.widget || '',
      tone: toneOf(attrs.tone),
    }))
}

// The records a tile speaks of: those of its action that meet its own conditions.
const within = (action, domain, fields, now) => dated(and(action.domain || [], domain), fields, now)

// What a tile shows, read with `ask` (the server's read_group for the action's model): a number, a share from 0 to 1, or null
// where there is nothing to say. `action` is bound to the person, `fields` are its model's.
export async function readTile(ask, tile, action, fields, now) {
  const total = async (domain) => {
    const got = await ask({ domain: within(action, domain, fields, now), groupby: [], aggregates: [tile.measure] })
    return got.groups.length ? got.groups[0][0] : null
  }
  if (!tile.of) {
    return total(tile.domain)
  }
  const [part, whole] = await Promise.all([total(and(tile.of, tile.domain)), total(tile.of)])
  return whole ? (part || 0) / whole : null
}

// The number of the one currency the amounts a tile adds up are in; 0 where they have several, and for what is no amount: a share,
// or how many there are.
export async function readTileCurrency(ask, tile, action, fields, now) {
  const [name, total] = tile.measure.split(':')
  return tile.of || !['sum', 'avg', 'min', 'max'].includes(total) ? 0 : (await readCurrencies(ask, within(action, tile.domain, fields, now), [name], fields))[name] || 0
}

// The text of a tile's number.
export function tileText(tile, value) {
  if (value === null || value === undefined) {
    return '–'
  }
  if (tile.of) {
    return `${Math.round(value * 100)} %`
  }
  if (tile.widget === 'float_time') {
    return hoursText(value)
  }
  const currency = currencyOf(tile.currency)
  if (currency) {
    return amountText(value, currency)
  }
  return tile.measure === COUNT ? formatNumber(Math.round(value)) : formatNumber(Math.round(value * 10) / 10, 1)
}
