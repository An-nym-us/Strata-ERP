// The lines of a table on a printed document as they are printed (src/documents): in which order, under which headings they stand together,
// and what is added up below them.
import { formatValue } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { orderOf } from './paperlooks.js'

// What two lines are compared by: the name of a linked record, else the value.
const weightOf = (value) => (value && typeof value === 'object' ? value.name || '' : value)
const isNothing = (value) => value === null || value === undefined || value === false || value === ''
function compared(one, other) {
  if (isNothing(one) || isNothing(other)) {
    return Number(isNothing(one)) - Number(isNothing(other))
  }
  return typeof one === 'string' ? one.localeCompare(String(other)) : Number(one) - Number(other)
}

// In the order the table says, each group where its first line comes. What is the same in all that is asked stays as it was.
function inOrder(list, fields, rows) {
  const order = orderOf(list.attrs.default_order).filter(({ name }) => fields[name])
  const sorted = [...rows].sort((one, other) => {
    const found = order.map(({ name, down }) => compared(weightOf(one[name]), weightOf(other[name])) * (down ? -1 : 1)).find(Boolean)
    return found || 0
  })
  const by = list.attrs.default_group_by
  if (!by) {
    return { order: sorted, groups: null }
  }
  const groups = new Map()
  for (const row of sorted) {
    const key = JSON.stringify(row[by] ?? null)
    groups.set(key, [...(groups.get(key) || []), row])
  }
  return { order: [...groups.values()].flat(), groups: [...groups.values()] }
}

// The line with what is added up, as the texts of its cells; null where nothing is. Its words stand in the first column that adds up
// nothing, else before each sum. Where lines are not shown their sum is not known here.
function sumsOf(columns, rows, more) {
  const isSummed = ({ node, field }) => Boolean(node.attrs.sum && field && ['integer', 'float', 'monetary'].includes(field.type))
  if (!columns.some(isSummed)) {
    return null
  }
  const free = columns.findIndex((column) => !isSummed(column))
  const words = [...new Set(columns.filter(isSummed).map(({ node }) => node.attrs.sum))].join(', ')
  return columns.map((column, nth) => {
    if (!isSummed(column)) {
      return nth === free ? words : ''
    }
    const { node: { attrs }, field } = column
    const total = rows.reduce((sum, row) => sum + (Number(row[attrs.name]) || 0), 0)
    const said = more ? '...' : formatValue(total, attrs.widget === 'monetary' ? { ...field, type: 'monetary', digits: 2 } : field)
    return free < 0 ? t('{0} {1}', attrs.sum, said) : said
  })
}

// `columns`: [{ node, field }], `lines`: what was read for the table (sheet.js). Gives { order: the lines in their order, heads: for each
// line the first line of its group where it is that one, else null, sums }.
export function tableLines(list, fields, columns, { rows, more }) {
  const { order, groups } = inOrder(list, fields, rows)
  const firsts = new Set((groups || []).map(([first]) => first))
  return { order, heads: order.map((row) => (firsts.has(row) ? row : null)), sums: rows.length ? sumsOf(columns, order, more) : null }
}
