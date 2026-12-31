// What a tile can be made of: its kinds, the records there are to count, and which of their fields fit where. The server refuses
// what does not; this only offers what will do.
import { COUNT, dimensionFrom, dimensionsOf, measuresOf } from '@client/charts/measures.js'
import { session } from '@client/server/api.js'
import { firstInTurn, inTurn } from '@client/shared/in-turn.js'
import { t } from '@client/shared/texts.js'
import { fitted } from '../kit/grid.js'
import { screensOf } from '../screens/buttons.js'
import { isNumber } from './sums.js'

export const MOST_TILES = 20 // as the server has it (DashboardContent.h)
export const MOST_COLUMNS = 5
export const MOST_VALUES = 3 // numbers in a cell of a table
export const MOST_RULES = 50 // their parts, as the database is asked

// By their words, with their icons and how large a new one is.
export const KINDS = [
  { type: 'number', icon: 'number', label: t('A number'), hint: t('How many, or how much'), span: 3, rows: 3 },
  { type: 'chart', icon: 'bars', label: t('A chart'), hint: t('Bars, a line or a pie'), span: 6, rows: 8 },
  { type: 'table', icon: 'wall', label: t('A table'), hint: t('Numbers by two things'), span: 8, rows: 9 },
  { type: 'records', icon: 'menu', label: t('A short list'), hint: t('The first or the latest few'), span: 6, rows: 7 },
  { type: 'sum', icon: 'numbers', label: t('Worked out'), hint: t('Out of other numbers on this dashboard'), span: 3, rows: 3 },
  { type: 'words', icon: 'words', label: t('Words'), hint: t('A heading or a note'), span: 4, rows: 3 },
]
export const kindOf = (tile) => KINDS.find((kind) => kind.type === tile.type)
export const calledSo = (tile) => (tile.title || '').trim() || kindOf(tile).label
// How a number of each record is made one for all of them.
export const HOWS = [['', t('Added up')], ['avg', t('The average')], ['min', t('The smallest')], ['max', t('The largest')]]

// The records one can count, by the menus people know: [{ model, action, name: "Sales / Orders", label: "Orders" }], every screen that
// lists some, as two of the same records may list others of them.
export const countableIn = (menus) =>
  menus
    .flatMap((app) => screensOf({ children: [app] }))
    .filter((one) => one.model)
    .map(({ model, id, name, label }) => ({ model, action: id, name, label }))
// The same where only the kind of record counts: each once, by the first menu it is in.
export const kindsIn = (menus) => countableIn(menus).filter((one, at, all) => all.findIndex((other) => other.model === one.model) === at)

const COMPARES = ['=', '!=', '<', '<=', '>', '>=', 'ilike', 'not ilike', '=ilike', 'in', 'not in'] // as the server has them (Conditions.cpp)
const isPlain = (value) => ['string', 'number', 'boolean'].includes(typeof value)
const isCompared = (how, value) => COMPARES.includes(how) && (how.endsWith('in') ? Array.isArray(value) && value.every(isPlain) : isPlain(value))
// Whether these are conditions of a field, an operator and a value, and what joins them.
export function areRules(parts) {
  const isRule = (part) => ['&', '|', '!'].includes(part) || (Array.isArray(part) && part.length === 3 && (['any', 'not any'].includes(part[1]) ? areRules(part[2]) : isCompared(part[1], part[2])))
  return Array.isArray(parts) && parts.length > 0 && parts.every(isRule)
}
// The rules a screen lists its records by, for a tile about it: none where it lists all, and null where a tile cannot have them, as they
// hang on who looks or on another record. `action`: as the client knows it.
export function rulesOf({ domain, domain_text: worked }) {
  if (domain ? !domain.length : !worked) {
    return []
  }
  return areRules(domain) && domain.length <= MOST_RULES ? domain : null
}

const LISTED = ['char', 'text', 'boolean', 'selection', 'many2one', 'integer', 'float', 'monetary', 'date', 'datetime']
const pairOf = ({ name, label }) => [name, label]

// `all`: the fields of a model as fields_get gives them. Gives choices, [[name, words], ...], of what can be a measure, a bar for each
// (`parts`: what of a date), a column and the date of a period.
export function fitting(all) {
  const byName = Object.fromEntries(all.map((field) => [field.name, field]))
  const own = all.filter((field) => field.searchable && LISTED.includes(field.type)).sort((one, other) => one.label.localeCompare(other.label))
  const groups = dimensionsOf(byName, session.user?.multi_company ? session.user.companies.length : 1)
  return {
    byName,
    measures: measuresOf(byName).slice(1).map(pairOf), // the first is how many there are
    groups: groups.map(pairOf),
    partsOf: (name) => groups.find((group) => group.name === name)?.parts || [],
    columns: own.map(pairOf),
    sorts: own.filter((field) => field.sortable).map(pairOf),
    dates: own.filter((field) => ['date', 'datetime'].includes(field.type)).map(pairOf),
  }
}

// A list of fields with the one that is chosen in it, also where that is gone or offered no more: the list would be blank, as if nothing
// was chosen. `label`: what it is called, where it is there.
export const withChosen = (choices, name, label) => (!name || choices.some(([one]) => one === name) ? choices : [...choices, [name, label || t('A field that is not there any more')]])

// `letter`: a tile's begins with t, and that of something readers can choose with f, as the server asks.
export const newId = (letter = 't') => `${letter}${Math.random().toString(36).slice(2, 10).padEnd(8, '0')}`

// The fields a new tile would show by itself, the best first: a row for the bars of a chart or the lines of a table, and one for each column
// of a list but its name. The company is in none: for most it is the same on every line.
const isGrouped = (type) => type === 'chart' || type === 'table'
const BARS = ['selection', 'many2one', 'date', 'datetime', 'boolean', 'char', 'integer', 'many2many']
function rowsFor(type, fits) {
  const ofType = (one) => fits.groups.map(([name]) => name).filter((name) => fits.byName[name].type === one && fits.byName[name].model !== 'res.company')
  const listed = (one) => ofType(one).filter((name) => fits.columns.some(([column]) => column === name))
  return isGrouped(type) ? [BARS.flatMap(ofType)] : type === 'records' ? [listed('many2one'), listed('selection')] : []
}
const MOST_TRIED = 6 // fields of a row that are asked about

// Of each row the first field that has more than one value in the records there are: '' where none has, and undefined where that is
// not known, as nothing could be asked or there are no records yet. `ask(body)`: the read_group of the model. They are asked one
// after the other, as most often the first will do.
export function tellingFields(type, fits, ask) {
  return inTurn(rowsFor(type, fits), async (row) => {
    let isKnown = false
    const ifTelling = async (name) => {
      try {
        const { groups } = await ask({ domain: [], groupby: [dimensionFrom(name, fits.byName).text], aggregates: [COUNT], limit: 2 })
        isKnown ||= groups.length > 0
        return groups.length > 1 && name
      } catch {
        return false
      }
    }
    return (await firstInTurn(row.slice(0, MOST_TRIED), ifTelling)) || (isKnown ? '' : undefined)
  })
}

// What a new tile says to begin with, where nobody said anything yet. `about`: { model, label, action: the screen it is made
// from, which it keeps as `from` for its maker to be told of }; null for words and sums. `telling`: the fields that say most (tellingFields).
export function newTile(type, about, fits, telling = []) {
  const { span, rows } = KINDS.find((kind) => kind.type === type)
  const tile = { id: newId(), type, col: 1, row: 1, span, rows }
  if (type === 'words') {
    return { ...tile, text: t('Write something here') }
  }
  if (type === 'sum') {
    return tile // of which numbers firstSum says (sums.js)
  }
  const source = { ...tile, title: about.label, model: about.model, ...(about.action ? { from: about.action } : {}) }
  if (type === 'number') {
    return source
  }
  // A chart and a table need a field all the same; a column that says the same on every line is left out of a list.
  const best = rowsFor(type, fits).map((row, nth) => telling[nth] || (isGrouped(type) || telling[nth] === undefined ? row[0] : ''))
  if (isGrouped(type)) {
    const [by] = best
    return by ? { ...source, by, ...(fits.partsOf(by).length ? { part: 'month' } : {}), ...(type === 'table' ? { values: [COUNT] } : {}) } : null
  }
  const called = ['name', 'display_name'].find((name) => fits.columns.some(([one]) => one === name)) || fits.columns.map(([name]) => name).find((name) => fits.byName[name].type === 'char')
  const fields = [called, ...best].filter(Boolean)
  const shown = fields.length ? fields : fits.columns.slice(0, 1).map(([name]) => name)
  return shown.length ? { ...source, fields: shown, most: 5 } : null
}

// How many rows a number needs for its lines: one more for what it is compared with, and one for its goal.
const LEAST_ROWS = kindOf({ type: 'number' }).rows
const rowsOf = (tile) => (isNumber(tile) ? LEAST_ROWS + Number(Boolean(tile.against)) + Number(Boolean(tile.goal)) : 0)
// A tile that says more than it did (`was`), as high as it needs to be.
export const grown = (tile, was) => (rowsOf(tile) > rowsOf(was) && tile.rows < rowsOf(tile) ? fitted({ ...tile, rows: rowsOf(tile) }) : tile)

// A tile without what says nothing: an empty choice is the same as none.
export const cleaned = (tile) => Object.fromEntries(Object.entries(tile).filter(([, value]) => !(value === '' || value === false || value === undefined || (Array.isArray(value) && !value.length))))
