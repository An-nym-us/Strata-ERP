// What the maker of a dashboard lets its readers choose: which fields a tile can follow a filter by, which it is offered by itself, and
// what comes of it when one is added, changed or taken off. The server refuses what does not fit; this only offers what will do.
import { shallowRef, watch } from 'vue'

import { fieldsOf } from '@client/shared/exchange.js'
import { choicesOf, completed } from './chosen.js'
import { fewAtOnce } from './reading.js'

export const MOST_FILTERS = 5 // as the server has it (DashboardContent.h)

const TYPES = { date: ['date', 'datetime'], link: ['many2one', 'many2many'], choice: ['selection', 'boolean'], text: ['char', 'text'] }
const byLabel = (one, other) => one.label.localeCompare(other.label)
// Whether a tile can follow a filter by this field. `keys`: the choices readers have; a field that does not know them all would count
// nothing for some.
export function canFollow(filter, field, keys = []) {
  const known = choicesOf(field).map(([key]) => key)
  return Boolean(field.searchable) && TYPES[filter.kind].includes(field.type) && (filter.kind !== 'link' || field.model === filter.model) && (filter.kind !== 'choice' || keys.every((key) => known.includes(key)))
}
const keysOf = (filter) => (filter.choices || []).map(([key]) => key)
export const followable = (filter, fields) => fields.filter((field) => canFollow(filter, field, keysOf(filter))).sort(byLabel)

// The field a tile follows a filter by where nobody said another: for a time the one it is about already, for records the first that
// leads to them, for the rest the one of the same name (`name`: of the field the filter was made for). '' where none does.
export function proposedField(filter, tile, fields, name = '') {
  const fits = followable(filter, fields).map((field) => field.name)
  return filter.kind === 'choice' || filter.kind === 'text' ? fits.find((one) => one === name) || '' : fits.find((one) => one === tile.date) || fits[0] || ''
}

export const isCounted = (tile) => tile.type !== 'words'
const lineOf = (tile, id) => (tile.follows || []).find((line) => line.filter === id)
// The tile as it follows a filter by a field; '' for not at all.
export function following(tile, id, field) {
  const { follows = [], ...rest } = tile
  const lines = [...follows.filter((line) => line.filter !== id), ...(field ? [{ filter: id, field }] : [])]
  return lines.length ? { ...rest, follows: lines } : rest
}
export const isFollowing = (tile, id) => Boolean(lineOf(tile, id))

// Whether a tile can be about a time that has one before it (HasTimeBefore in DashboardContent.cpp).
export const hasTimeBefore = (tile, filters) => Boolean(tile.period && tile.period !== 'late') || filters.some((filter) => filter.kind === 'date' && isFollowing(tile, filter.id))
// A tile without what cannot be: a comparison where there is no time before.
export function settled(tile, filters) {
  const { against, ...rest } = tile
  return against && !hasTimeBefore(tile, filters) ? rest : tile
}

// The tiles with a new filter: each that can follow it does. `name`: of the field it is for, where it is for one.
export function withFilter(items, filter, name = '') {
  return Promise.all(items.map(async (tile) => {
    const fields = isCounted(tile) ? await fieldsOf(tile.model).catch(() => []) : [] // gone with its app: it follows nothing new
    return following(tile, filter.id, proposedField(filter, tile, fields, name))
  }))
}
// A new tile as it follows what readers can choose already. `filters`: as completed() gives them.
export function followingAll(tile, filters, items, fields) {
  const nameOf = ({ id }) => lineOf(items.find((one) => isFollowing(one, id)) || {}, id)?.field || ''
  return filters.reduce((one, filter) => following(one, filter.id, proposedField(filter, tile, fields, nameOf(filter))), tile)
}
export const withoutFilter = (items, filters, id) => items.map((tile) => settled(following(tile, id, ''), filters))

// What tiles are about that readers could choose by: for records [{ model, label }], as the fields call them, those of most tiles first;
// for the others the fields themselves, one for each name, [{ name, label, field }].
export async function offeredFor(kind, items) {
  const all = (await Promise.all(items.filter(isCounted).map((tile) => fieldsOf(tile.model).catch(() => [])))).flat().filter((field) => field.searchable && TYPES[kind].includes(field.type))
  const keyOf = kind === 'link' ? (field) => field.model : (field) => field.name
  const met = new Map()
  for (const field of all) {
    const key = keyOf(field)
    met.set(key, { key, label: met.get(key)?.label || field.label, field: met.get(key)?.field || field, times: (met.get(key)?.times || 0) + 1 })
  }
  const found = [...met.values()].sort((one, other) => other.times - one.times || byLabel(one, other))
  if (kind !== 'link') {
    return found
  }
  const areThere = await Promise.all(found.map((one) => fewAtOnce(() => fieldsOf(one.key)).then(() => true, () => false))) // records this person may not read are nothing to choose by
  return found.filter((_, at) => areThere[at])
}

// The fields one link away that a tile could follow a filter by. Of several linked records one could be late enough and another early
// enough, so for a time there has to be a single one.
export async function furtherFields(filter, model) {
  const links = (await fieldsOf(model)).filter((field) => field.searchable && field.model && (field.type === 'many2one' || (filter.kind !== 'date' && ['one2many', 'many2many'].includes(field.type))))
  const found = await Promise.all(links.map(async (link) => {
    const fields = await fewAtOnce(() => fieldsOf(link.model)).catch(() => []) // not for this person
    return followable(filter, fields).map((field) => ({ name: `${link.name}.${field.name}`, label: `${link.label}: ${field.label}` }))
  }))
  return found.flat().sort(byLabel)
}

// What readers can choose on the dashboard that is worked on, with what its fields tell (completed); known a moment after it changes.
export function useFilters(board) {
  const found = shallowRef([])
  let turn = 0 // only the latest reading counts
  const asked = () => JSON.stringify([board.filters, (board.items || []).map((tile) => [tile.model, tile.follows, tile.row, tile.col])])
  watch(asked, async () => {
    turn += 1
    const mine = turn
    const next = await completed(board.filters || [], board.items || [])
    if (mine === turn) {
      found.value = next
    }
  }, { immediate: true })
  return found
}
