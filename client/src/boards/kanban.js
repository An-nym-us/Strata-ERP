// What a board works out with no screen and no server: the parts of its view, its columns from the
// server's groups, where a dragged card would land, and what a board was like when it was left.
import { written } from '../views/pyexpr.js'
import { withCurrencies } from '../shared/money.js'
import { toneOf } from '../shared/states.js'
import { formatGroup } from '../shared/words.js'
import { fieldNames, isOff } from '../views/views.js'

export const PAGE = 40 // cards a column starts with, and how many more come as one scrolls

// What the view says: { card, menu: their elements, fields: the names it needs, groupBy, color,
// progress: { field, tones, sum } | null, opens: the action a card opens or '', canOpen: whether a press on one
// opens anything (can_open="0": only its own buttons do something), quick }.
export function boardParts(arch, fields) {
  const part = (name) => arch.children.find((node) => node.tag === name) || null
  const card = part('card') || { tag: 'card', attrs: {}, children: [{ tag: 'field', attrs: { name: 'name' }, children: [] }] }
  const names = new Set(fieldNames(arch, fields).filter((name) => Object.hasOwn(fields, name)))
  const color = arch.attrs.highlight_color && Object.hasOwn(fields, arch.attrs.highlight_color) ? arch.attrs.highlight_color : ''
  const bar = arch.children.find((node) => node.tag === 'progressbar' && Object.hasOwn(fields, node.attrs.field))
  let progress = null
  if (bar) {
    const colors = written(bar.attrs.colors, {}, {})
    progress = { field: bar.attrs.field, tones: Object.entries(colors).map(([value, name]) => ({ value, tone: toneOf(name) })), sum: Object.hasOwn(fields, bar.attrs.sum_field) ? bar.attrs.sum_field : '' }
    names.add(progress.field)
  }
  if (color) {
    names.add(color)
  }
  return {
    card,
    menu: part('menu'),
    fields: withCurrencies([...names], fields),
    groupBy: arch.attrs.default_group_by || '',
    color,
    progress,
    catalogOf: arch.attrs.catalog_of || '',
    opens: arch.attrs.type === 'action' ? arch.attrs.action || '' : '',
    canOpen: !isOff(arch.attrs.can_open),
    quick: !isOff(arch.attrs.quick_create),
    newColumns: !isOff(arch.attrs.group_create),
    draggable: !isOff(arch.attrs.records_draggable),
  }
}

const keyOf = (value) => (value === null || value === undefined || value === false ? '' : String(value))

// The columns of a grouping, from read_group's answer (its rows are [key, count, sum?, what tells its currency?]). A choice
// field has a column for every choice. `kept`: what the board was like before (keptBoard); `currencyIn(cells, count)`: the
// number of the one currency a sum is in, or 0.
export function columnsOf(got, field, by, kept, currencyIn = () => 0) {
  const columns = got.groups.map((row) => {
    const value = Array.isArray(row[0]) ? row[0][0] : row[0]
    return { key: keyOf(value), value, label: formatGroup(row[0], field, by), count: row[1], sum: row[2], currency: currencyIn(row.slice(3), row[1]), folded: (got.folded || []).includes(value) }
  })
  const ordered = []
  if (field.type === 'selection') {
    const none = columns.find((column) => column.key === '')
    if (none) {
      ordered.push(none)
    }
    for (const choice of field.selection) {
      ordered.push(columns.find((column) => column.value === choice.value) || { key: keyOf(choice.value), value: choice.value, label: choice.label, count: 0, sum: 0, folded: false })
    }
  } else {
    ordered.push(...columns)
  }
  return ordered.map((column) => {
    const before = (kept && kept.columns[column.key]) || {}
    const folded = before.folded === undefined ? column.folded : before.folded // its cards are not read until it is opened
    return { ...column, sum: column.sum || 0, folded, only: before.only || '', records: [], asked: before.shown || PAGE, loading: !folded, progress: {} }
  })
}

// What a board was like before, or null, with its columns folded and open as the person made them (`folds`: a Map by their keys).
// Any other column starts as its stage says.
export function withFolds(kept, folds) {
  const columns = { ...(kept && kept.columns) }
  for (const [key, folded] of folds) {
    columns[key] = { ...columns[key], folded }
  }
  return { columns }
}

// Takes the counts of the progress bar ([column, value, count] rows) into the columns.
export function takeProgress(columns, groups) {
  for (const column of columns) {
    column.progress = {}
  }
  for (const [key, value, count] of groups) {
    const column = columns.find((one) => one.key === keyOf(Array.isArray(key) ? key[0] : key))
    if (column) {
      column.progress[keyOf(value)] = count
    }
  }
}

// The parts of a column's bar: what the view gives a colour, then the rest, each with its share.
export function barOf(column, progress, choices = []) {
  const total = Object.values(column.progress).reduce((sum, count) => sum + count, 0)
  if (!total) {
    return []
  }
  const label = (value) => (choices.find((choice) => choice.value === value) || { label: value }).label
  const parts = progress.tones.map(({ value, tone }) => ({ value, tone, label: label(value), count: column.progress[value] || 0 })).filter((part) => part.count)
  const named = parts.reduce((sum, part) => sum + part.count, 0)
  if (total > named) {
    parts.push({ value: '', tone: 'plain', label: '', count: total - named })
  }
  return parts.map((part) => ({ ...part, share: (100 * part.count) / total }))
}

// Where in a column a card let go at height `y` goes: before the first card whose middle is below it.
export function placeAt(middles, y) {
  const at = middles.findIndex((middle) => y < middle)
  return at < 0 ? middles.length : at
}

// Boards as they were left, by their address, so that coming back finds the same cards at the same
// height. Only the latest few are kept.
const boards = new Map()
const KEPT = 30

export function keepBoard(place, board) {
  boards.delete(place)
  boards.set(place, board)
  if (boards.size > KEPT) {
    boards.delete(boards.keys().next().value)
  }
}
export const keptBoard = (place) => boards.get(place) || null
