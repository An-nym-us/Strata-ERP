// What a table asks the server for, and the lines and columns that come of the answers. Its totals are asked for as its cells are and never
// added up here: an average of averages is another number, and what was cut off would be missing.
import { arranged, groupsOf, isDate, onlyThese } from '@client/charts/chart.js'
import { COUNT, conditionOf, dimensionFrom, groupOf } from '@client/charts/measures.js'
import { pivotText } from '@client/charts/pivot.js'
import { and } from '@client/shared/domain.js'
import { firstMenuOf, loadAction } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { isAddedUp, measureOf, totalOf } from './measured.js'

export const MOST_LINES = 20
export const MOST_ACROSS = 8

const isNothing = (group) => group.value === null
// By what a group is found in another answer. No text at all and an empty one are two groups to the server, though both are called "None".
const keyOf = (group) => JSON.stringify(group.value)

// What stands along one side: { dimension, groups: the largest of them, of a date the latest and last what has none, cut: whether there are
// more }. Of dates groupsOf gives all there are.
async function sideOf(ask, domain, dimension, total, most) {
  const { groups, cut } = await groupsOf(ask, domain, dimension, total, most)
  const inOrder = isDate(dimension) ? [...groups.filter((group) => !isNothing(group)), ...groups.filter(isNothing)] : groups
  return { dimension, groups: inOrder.slice(0, most).map((group) => ({ ...group, key: keyOf(group) })), cut: cut || inOrder.length > most }
}
const withinSide = (side) => (side.cut ? onlyThese(side.dimension, side.groups) : [])
const cutOf = (side) => (side?.cut ? (isDate(side.dimension) ? 'dates' : 'groups') : '')

const placeOf = (...keys) => JSON.stringify(keys)
// The numbers of an answer by the groups they stand for. Where there are records a sum of nothing is 0, and an average is none (null).
function numbersOf({ groups }, dimensions, values) {
  const isSum = values.map(isAddedUp)
  return new Map(groups.map((row) => [placeOf(...dimensions.map((one, at) => keyOf(groupOf(row[at], one)))), row.slice(dimensions.length).map((value, at) => value ?? (isSum[at] ? 0 : null))]))
}

// The lines from top to bottom. `firstOf(group)`: the first number of its total, null for none, which comes last whatever the order.
function inLineOrder(groups, dimension, order, firstOf) {
  if (isDate(dimension)) {
    return groups // the latest first, as they were read
  }
  const compare = dimension.field.type === 'integer' ? (one, other) => one.value - other.value : (one, other) => one.label.localeCompare(other.label) // 9 comes before 10
  const byName = (one, other) => Number(isNothing(one)) - Number(isNothing(other)) || compare(one, other)
  const bySize = (one, other) => {
    const [first, second] = [firstOf(one), firstOf(other)]
    if (first === null || second === null) {
      return Number(first === null) - Number(second === null)
    }
    return order === 'asc' ? first - second : second - first
  }
  return [...groups].sort(order === 'name' ? byName : bySize)
}

// { by, across: what its lines and its columns are of (null for one column alone), measures, values: one for each number of a cell; lines:
// [{ key, label, within, cells: the numbers for each column, all }], columns: [{ key, label, within, all }], all: the numbers of the whole,
// cut: { lines, columns }: 'dates', 'groups' or '' }. `within`: the conditions of the records behind it. A number is null where there is none.
// What was saved between two of its questions may be in one answer and not in another: what stands in all of them is drawn.
export async function readTable(ask, tile, fields, { domain }) {
  const by = dimensionFrom(tile.part ? `${tile.by}:${tile.part}` : tile.by, fields)
  const across = tile.across ? dimensionFrom(tile.across_part ? `${tile.across}:${tile.across_part}` : tile.across, fields) : null
  if (!by || (tile.across && !across)) {
    throw new Error(t('Could not be read.'))
  }
  const values = tile.values.map((name) => ({ measure: name === COUNT ? '' : name, how: tile.how }))
  const measures = values.map((value) => measureOf(value, fields))
  const aggregates = values.map(totalOf)
  const askGroups = (body) => ask('read_group', body)
  const [down, along] = await Promise.all([sideOf(askGroups, domain, by, aggregates[0], MOST_LINES), across && sideOf(askGroups, domain, across, aggregates[0], MOST_ACROSS)])
  const read = async (dimensions, ...within) => numbersOf(await askGroups({ domain: and(domain, ...within), groupby: dimensions.map((one) => one.text), aggregates }), dimensions, values)
  const [ofLines, ofColumns, ofCells, whole] = await Promise.all([
    read([by], withinSide(down)),
    along && read([across], withinSide(along)),
    along && read([by, across], withinSide(down), withinSide(along)),
    read([]),
  ])
  const none = values.map(() => null)
  const totalsIn = (numbers) => (group) => ({ key: group.key, label: group.label, within: conditionOf(numbers === ofLines ? by : across, group.value), all: numbers.get(placeOf(group.key)) })
  const thereIn = (groups, numbers) => groups.filter((group) => numbers.has(placeOf(group.key)))
  const bySize = (group) => ({ ...group, total: ofColumns.get(placeOf(group.key))[0] ?? -Number.MAX_VALUE }) // what has no number comes after all others
  const columns = along ? arranged(thereIn(along.groups, ofColumns).map(bySize), across, '').map(totalsIn(ofColumns)) : []
  const lines = inLineOrder(thereIn(down.groups, ofLines), by, tile.order, (group) => ofLines.get(placeOf(group.key))[0]).map(totalsIn(ofLines))
  return {
    by,
    across,
    measures,
    values,
    lines: lines.map((line) => ({ ...line, cells: columns.map((column) => ofCells.get(placeOf(line.key, column.key)) || none) })),
    columns,
    all: whole.get(placeOf()) || none,
    cut: { lines: cutOf(down), columns: cutOf(along) },
  }
}

// What the address of a list says more for the whole table, as the pivot table of the ERP. `said`: as readTable gives it.
export const pivotOf = ({ by, across, measures }) => ({ v: 'pivot', r: pivotText({ measures, rows: [by], cols: across ? [across] : [] }) })
// Whether the entry of the menu that a tile's records are opened in has such a table.
export async function hasPivot(menus, model) {
  const found = firstMenuOf(menus, model)
  return Boolean(found) && (await loadAction(found.action)).view_mode.includes('pivot')
}
