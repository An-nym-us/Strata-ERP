// What a reader chooses for a whole dashboard: read from the address and written into it, as words, and as conditions for the tiles that
// follow. Their own browser adds it to questions they could ask anyway; the server of Studio is never told of it.
// What is chosen by a filter, `value`: a time as periods.js has it, or a word, as text; records and choices as a list. Empty where it is off.
import { session } from '@client/server/api.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { inTurn } from '@client/shared/in-turn.js'
import { nameOf } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { same } from '../kit/written.js'
import { isTime, periodDomain, timeName } from './periods.js'

export const MOST_CHOSEN = 20 // records or choices of one filter
export const LONGEST_WORD = 100 // letters
export const ME = 'me' // whoever is looking, among people

// By their words, for the editor; and what a filter without a name is called where its field is not there.
export const KINDS_OF_FILTER = [
  { kind: 'date', icon: 'clock', label: t('A time'), hint: t('This month, last year, or from one day to another.') },
  { kind: 'link', icon: 'link', label: t('A record'), hint: t('A customer, a product, a person.') },
  { kind: 'choice', icon: 'choice', label: t('One of a few'), hint: t('The state of an order, for example.') },
  { kind: 'text', icon: 'text', label: t('A word'), hint: t('Something the records contain.') },
]
export const kindOfFilter = ({ kind }) => KINDS_OF_FILTER.find((one) => one.kind === kind)

// ---- the fields tiles follow by ----

// The fields of a model by their names, and of `paths` those one link away: "order_id.date_order", called "Order: Date".
export async function knownFields(model, paths = []) {
  const known = Object.fromEntries((await fieldsOf(model)).map((field) => [field.name, field]))
  const further = paths.filter((path) => path.includes('.'))
  await inTurn(further, async (path) => {
    const [link, name] = path.split('.')
    const field = known[link]?.model && (await fieldsOf(known[link].model)).find((one) => one.name === name)
    if (field) {
      known[path] = { ...field, name: path, label: `${known[link].label}: ${field.label}` }
    }
  })
  return known
}
export const followedFields = (tile) => (tile.follows || []).map((line) => line.field)
const lineOf = (tile, { id }) => tile.follows?.find((line) => line.filter === id)

// What can be chosen of a field with a few values: [[key, words], ...]; none of any other.
export const choicesOf = (field) => (field?.type === 'boolean' ? [['yes', t('Yes')], ['no', t('No')]] : (field?.selection || []).map(({ value, label }) => [String(value), label]))

// The filters with what only their fields tell: `name`, as the first tile that follows calls it where the maker gave none, `choices`, and
// `isKnown`, whether such a field is there. A field that cannot be read is one that is not there.
export const completed = (filters, items) => {
  const inOrder = [...items].sort((one, other) => one.row - other.row || one.col - other.col)
  return Promise.all(filters.map(async (filter) => {
    const tile = inOrder.find((one) => lineOf(one, filter))
    const path = tile && lineOf(tile, filter).field
    const field = tile && (await knownFields(tile.model, [path]).catch(() => ({})))[path]
    return { ...filter, name: (filter.label || '').trim() || field?.label || kindOfFilter(filter).label, choices: filter.kind === 'choice' ? choicesOf(field) : [], isKnown: Boolean(field) }
  }))
}

// ---- the address ----

const isList = ({ kind }) => kind === 'link' || kind === 'choice'
const without = (list) => list.filter((one, at) => list.indexOf(one) === at)
// Choices that are there now; all of them where that is not known.
const thoseThere = (filter, keys) => (filter.choices?.length ? keys.filter((key) => filter.choices.some(([known]) => known === key)) : keys)

// What a filter begins with.
export function startOf(filter) {
  const start = filter.start || ''
  return isList(filter) ? (filter.kind === 'choice' ? thoseThere(filter, [start]).filter(Boolean) : start ? [start] : []) : start
}

const RECORD = /^[1-9]\d{0,14}$/u
function recordsFrom({ model }, parts) {
  if (parts.length === 1 && parts[0] === ME) {
    return model === 'res.users' ? parts : []
  }
  return parts.every((one) => RECORD.test(one)) ? parts.map(Number) : []
}
// What a part of the address says for a filter; null where that is nothing it could be. Each choice is decoded by itself, as its key could
// hold a comma.
function valueFrom(filter, text) {
  if (text === '') {
    return isList(filter) ? [] : ''
  }
  if (filter.kind === 'date') {
    return isTime(decodeURIComponent(text)) ? decodeURIComponent(text) : null
  }
  if (filter.kind === 'text') {
    const word = decodeURIComponent(text)
    return word.trim() && word.length <= LONGEST_WORD ? word : null
  }
  const parts = without(filter.kind === 'link' ? decodeURIComponent(text).split(',') : text.split(',').map(decodeURIComponent))
  const fits = filter.kind === 'choice' ? thoseThere(filter, parts) : recordsFrom(filter, parts)
  return fits.length && parts.length <= MOST_CHOSEN ? fits : null
}
function readPart(filter, text) {
  try {
    return valueFrom(filter, text)
  } catch {
    return null // letters of an address that are none
  }
}

const partsOf = (query) => query.split('&').filter(Boolean).map((part) => [part.split('=', 1)[0], part.split('=').slice(1).join('=')])
// What is chosen by each filter, by their ids. `query`: the part of an address behind "?". What fits no filter is as if it was not there.
export function chosenFrom(query, filters) {
  const said = new Map(partsOf(query))
  return Object.fromEntries(filters.map((filter) => [filter.id, (said.has(filter.id) ? readPart(filter, said.get(filter.id)) : null) ?? startOf(filter)]))
}
const isStart = (filter, value) => same(value, startOf(filter))
// That part of the address for what is chosen: all else it says stays, and what stands at its start is left out.
export function queryOf(query, chosen, filters) {
  const others = partsOf(query).filter(([key]) => !filters.some((filter) => filter.id === key)).map(([key, text]) => `${key}=${text}`)
  const own = filters.filter((filter) => !isStart(filter, chosen[filter.id])).map((filter) => {
    const value = chosen[filter.id]
    return `${filter.id}=${isList(filter) ? value.map(encodeURIComponent).join(',') : encodeURIComponent(value)}`
  })
  return [...others, ...own].join('&')
}

// ---- in words ----

const PEOPLE = ['res.partner', 'res.users', 'hr.employee']
const MOST_NAMED = 2
// The name of a record that is chosen; one that is gone and one that is kept from this person are told in the same words.
function recordName(model, id) {
  const name = id === ME ? t('You') : nameOf(model, id)
  return name === `#${id}` ? t('A record you cannot see') : name
}
// What a filter says is chosen.
export function wordsFor(filter, value) {
  if (!value.length) {
    return filter.kind === 'date' ? t('As each tile says') : PEOPLE.includes(filter.model) ? t('Everybody') : t('All')
  }
  if (!isList(filter)) {
    return filter.kind === 'date' ? timeName(value) : `"${value}"`
  }
  const names = value.slice(0, MOST_NAMED).map((one) => (filter.kind === 'link' ? recordName(filter.model, one) : filter.choices?.find(([key]) => key === one)?.[1] || one)).join(', ')
  return value.length > MOST_NAMED ? t('{0} and {1} more', names, value.length - MOST_NAMED) : names
}

// ---- for the tiles ----

// Whether a tile asks for records, so that it can follow something. A sum follows what it is made of follows (partOfSum in sums.js).
export const isCounted = (tile) => tile.type !== 'words' && tile.type !== 'sum'

// What of it is for one tile: { picked: [{ kind, field, value, words }], what is on that it follows; aside: the names of what is on and it
// does not follow; narrowed: whether something it follows is another than its maker had it }.
export function partFor(tile, filters, chosen) {
  const isOn = (filter) => chosen[filter.id].length > 0
  const followed = filters.filter((filter) => lineOf(tile, filter))
  return {
    // The names of records stay out of the words: these go into the address of the list behind the tile.
    picked: followed.filter(isOn).map((filter) => ({ kind: filter.kind, field: lineOf(tile, filter).field, value: chosen[filter.id], words: filter.kind === 'link' ? filter.name : wordsFor(filter, chosen[filter.id]) })),
    aside: isCounted(tile) ? filters.filter((filter) => isOn(filter) && !followed.includes(filter)).map((filter) => filter.name) : [],
    narrowed: followed.some((filter) => !isStart(filter, chosen[filter.id])),
  }
}
// What makes a tile ask again.
export const askedFor = (picked = []) => JSON.stringify(picked.map(({ kind, field, value }) => [kind, field, value]))

// The conditions for one thing that was picked.
export function conditionsOf({ kind, field, value }, fields, today) {
  if (kind === 'date') {
    return periodDomain(fields[field], value, today)
  }
  if (kind === 'link') {
    return [[field, 'in', value.map((one) => (one === ME ? session.user.uid : one))]]
  }
  if (kind === 'text') {
    return [[field, 'ilike', value]]
  }
  if (fields[field].type === 'boolean') {
    return value.length > 1 ? [] : [[field, '=', value[0] === 'yes']]
  }
  return [[field, 'in', value]]
}
