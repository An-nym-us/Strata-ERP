// Which currency an amount is in, for the sign beside it: of a record its own currency field says so, and of a total only the
// records that were added up, all of which must have the same one. A currency field the person may not see is not among the
// fields the server told of: nothing is asked of it then, and the amount stands as a bare number.
import { currencyOf } from './store.js'

// The field that names the currency of an amount; '' for anything else, and where the person is not shown it.
function currencyField(field, fields) {
  const name = field && field.type === 'monetary' ? field.currency_field : ''
  return name && Object.hasOwn(fields, name) && fields[name].type === 'many2one' ? name : ''
}

// `names` with the currency fields of the amounts among them, which few views show.
export const withCurrencies = (names, fields) => [...new Set([...names, ...names.map((name) => currencyField(fields[name], fields)).filter(Boolean)])]

const idOf = (value) => (Array.isArray(value) ? value[0] : value && typeof value === 'object' ? value.id : value) || 0

// How the currency of an amount in a record is written (store.js); null for no amount, and while or where that is not known.
export const currencyIn = (field, record) => (field && field.type === 'monetary' && record ? currencyOf(idOf(record[field.currency_field])) : null)

// The currencies that lines have from the record they stand in (`inverse` leads to it: related="order_id.currency_id"), as its form
// holds them now: { name of the line's field: value }. A line itself has the one that was saved last.
export function currenciesOfRecord(fields, inverse, values) {
  const names = new Set(Object.values(fields).map((field) => currencyField(field, fields)).filter(Boolean))
  const sources = [...names].map((name) => [name, (fields[name].related || '').split('.')])
  return Object.fromEntries(sources.filter(([, path]) => path.length === 2 && path[0] === inverse && Object.hasOwn(values, path[1])).map(([name, path]) => [name, values[path[1]]]))
}

// The number of the one currency all of `records` have an amount of `field` in; 0 where they differ, or one has none.
export function sharedCurrency(field, records) {
  const ids = new Set(records.map((record) => idOf(record[field.currency_field])))
  return field.type === 'monetary' && ids.size === 1 ? [...ids][0] : 0
}

// ---- totals the server adds up ----------------------------------------------------------------

const CELLS = ['min', 'max', 'count']
// What is asked beside the totals of `names`, so that it is known and not guessed whether all their records have one currency: the
// least and the greatest of them are the same, and no record is without one. { aggregates, idsIn(cells, count) }: `cells` are the
// answers to those, `count` how many records were added up, and what comes back the number of the currency by name, 0 for none.
// speed: three more totals over the same records for each currency field
export function currencyTotals(names, fields) {
  const asked = [...new Set(names.map((name) => currencyField(fields[name], fields)).filter((name) => name && fields[name].sortable))]
  const idsIn = (cells, count) => {
    const found = asked.map((_, at) => cells.slice(at * CELLS.length, (at + 1) * CELLS.length))
    const only = found.map(([least, most, filled]) => (count > 0 && filled === count && idOf(least) === idOf(most) ? idOf(least) : 0))
    return Object.fromEntries(names.map((name) => [name, only[asked.indexOf(currencyField(fields[name], fields))] || 0]))
  }
  return { aggregates: asked.flatMap((name) => CELLS.map((cell) => `${name}:${cell}`)), idsIn }
}

// The same for the numbers of a whole screen, asked for by themselves: `ask` is the server's read_group.
export async function readCurrencies(ask, domain, names, fields) {
  const { aggregates, idsIn } = currencyTotals(names, fields)
  if (!aggregates.length) {
    return {}
  }
  const [cells] = (await ask({ domain, groupby: [], aggregates: ['__count', ...aggregates] })).groups
  return cells ? idsIn(cells.slice(1), cells[0]) : {}
}
