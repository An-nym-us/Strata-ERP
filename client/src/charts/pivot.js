// What a pivot table works out with no screen: the trees of its rows and columns, what they ask
// the server for, and the cells where they cross.
import { and, or } from '../shared/domain.js'
import { COUNT, conditionOf, dimensionFrom, groupOf, totalOf } from './measures.js'
import { firstInTurn } from '../shared/in-turn.js'
import { t } from '../shared/texts.js'

const MOST_ROWS = 500 // of one level
const MOST_COLUMNS = 60
const OPENED = 30 // a level with no more groups than this starts with all of them opened

// The table an address asks for, "amount_total+__count,partner_id+state,date_order:month" (its
// measures, rows and columns), or the one the view describes.
export function pivotFrom(text, parts, fields, measures, chosen = []) {
  const said = String(text || '').split(',').map((list) => list.split('+').filter(Boolean))
  const named = text ? said[0] : parts.measures
  const counts = !text && (!named.length || ['1', 'true', 'True'].includes(parts.attrs.display_quantity))
  const shown = [...named, ...(counts ? [COUNT] : [])].map((name) => measures.find((measure) => measure.name === name)).filter(Boolean)
  const used = new Set()
  const dimensions = (texts) =>
    texts
      .map((one) => dimensionFrom(one, fields))
      .filter((one) => one && !used.has(one.text) && used.add(one.text))
  const rows = dimensions([...chosen, ...(text ? said[1] || [] : parts.groups.filter((group) => group.type !== 'col').map((group) => group.text))])
  return { measures: shown.length ? shown : [measures[0]], rows, cols: dimensions(text ? said[2] || [] : parts.groups.filter((group) => group.type === 'col').map((group) => group.text)) }
}
export function pivotText(pivot) {
  const list = (ones, name) => ones.map((one) => one[name]).join('+')
  return [list(pivot.measures, 'name'), list(pivot.rows, 'text'), list(pivot.cols, 'text')].join(',')
}

// `names`: what it and the groups it stands under are called.
const nodeOf = (path, names, domain) => ({ path, key: JSON.stringify(path), label: names[names.length - 1] || t('Total'), names, depth: path.length, domain, children: [], open: false })
export const cellKey = (row, column) => `${row.key}|${column.key}`

const ONE_GO = 20000 // lines of all levels and crossings asked at once; a table with more asks level by level

// A tree from the lines of each level that are already read: under each open group the groups of the next level, and a
// level with more than `most` cut, as level by level.
function treeOf(dimensions, most, opened, linesAt) {
  const root = nodeOf([], [], [])
  let level = [root]
  let cut = false
  for (let depth = 0; depth < dimensions.length; depth += 1) {
    for (const node of level) {
      const said = opened.get(node.key)
      node.open = said === undefined ? depth === 0 || level.length <= OPENED : said
    }
    const parents = new Map(level.filter((node) => node.open).map((node) => [node.key, node]))
    if (!parents.size) {
      break
    }
    const used = dimensions.slice(0, depth + 1)
    const lines = linesAt(depth + 1).filter((line) => parents.has(JSON.stringify(used.slice(0, -1).map((one, at) => groupOf(line[at], one).key))))
    cut ||= lines.length > most
    const next = []
    for (const line of lines.slice(0, most)) {
      const groups = used.map((one, at) => groupOf(line[at], one))
      const parent = parents.get(JSON.stringify(groups.slice(0, -1).map((group) => group.key)))
      const own = groups[depth]
      const node = nodeOf([...parent.path, own.key], [...parent.names, own.label], and(parent.domain, conditionOf(used[depth], own.value)))
      parent.children.push(node)
      next.push(node)
    }
    level = next
  }
  return { root, cut }
}

// Each of the row levels with each of the column levels, the whole among them: the lines of each, or null.
async function attemptOneGo(ask, domain, { measures, rows, cols }, opened) {
  const sets = []
  for (let down = 0; down <= rows.length; down += 1) {
    for (let right = 0; right <= cols.length; right += 1) {
      sets.push({ down, right, texts: [...rows.slice(0, down), ...cols.slice(0, right)].map((one) => one.text) })
    }
  }
  let got
  try {
    got = await ask({ domain, groupby: [...rows, ...cols].map((one) => one.text), aggregates: measures.map(totalOf), grouping_sets: sets.map((set) => set.texts), limit: ONE_GO })
  } catch {
    return null
  }
  if (!got || !got.sets || got.more) {
    return null
  }
  const cells = new Map()
  const linesAt = (down, right) => got.sets[sets.findIndex((set) => set.down === down && set.right === right)]
  sets.forEach((set, at) => {
    for (const line of got.sets[at]) {
      const keys = [...rows.slice(0, set.down), ...cols.slice(0, set.right)].map((one, place) => groupOf(line[place], one).key)
      cells.set(`${JSON.stringify(keys.slice(0, set.down))}|${JSON.stringify(keys.slice(set.down))}`, line.slice(keys.length))
    }
  })
  const across = treeOf(rows, MOST_ROWS, opened, (depth) => linesAt(depth, 0))
  const over = treeOf(cols, MOST_COLUMNS, opened, (depth) => linesAt(0, depth))
  if (!cells.has(cellKey(across.root, over.root))) {
    cells.set(cellKey(across.root, over.root), measures.map(() => 0))
  }
  return { row: across.root, column: over.root, cells, cut: across.cut || over.cut, most: { rows: MOST_ROWS, columns: MOST_COLUMNS } }
}

// The table asked level by level: only what stands under an open group, then the crossings of what is shown.
async function readByLevels(ask, domain, { measures, rows, cols }, opened) {
  const aggregates = measures.map(totalOf)
  const cells = new Map()
  // A tree's groups, level by level: only what stands under a group that is open is asked for.
  async function tree(dimensions, most, keep) {
    const root = nodeOf([], [], [])
    const levels = [[root]]
    let cut = false
    // Each level asks for what stands under the one before; without an open group there is no next one.
    await firstInTurn(dimensions, async (_dimension, depth) => {
      const level = levels.at(-1)
      for (const node of level) {
        const said = opened.get(node.key)
        node.open = said === undefined ? depth === 0 || level.length <= OPENED : said
      }
      const parents = new Map(level.filter((node) => node.open).map((node) => [node.key, node]))
      if (!parents.size) {
        return true
      }
      const within = depth === 0 ? [] : or(...[...parents.values()].map((node) => node.domain))
      const used = dimensions.slice(0, depth + 1)
      const got = await ask({ domain: and(domain, within), groupby: used.map((one) => one.text), aggregates, limit: most + 1 })
      cut ||= got.groups.length > most
      const next = new Map()
      for (const row of got.groups.slice(0, most)) {
        const groups = used.map((one, at) => groupOf(row[at], one))
        const parent = parents.get(JSON.stringify(groups.slice(0, -1).map((group) => group.key)))
        if (!parent) {
          continue
        }
        const own = groups[depth]
        const node = nodeOf([...parent.path, own.key], [...parent.names, own.label], and(parent.domain, conditionOf(used[depth], own.value)))
        if (!next.has(node.key)) {
          parent.children.push(node)
          next.set(node.key, node)
          cells.set(keep(node, root), row.slice(used.length))
        }
      }
      levels.push([...next.values()])
      return false
    })
    return { root, levels, cut }
  }
  const [all, across, over] = await Promise.all([
    ask({ domain, groupby: [], aggregates }),
    tree(rows, MOST_ROWS, (node, root) => cellKey(node, root)),
    tree(cols, MOST_COLUMNS, (node, root) => cellKey(root, node)),
  ])
  cells.set(cellKey(across.root, over.root), all.groups[0] || measures.map(() => 0))
  const crossings = []
  for (let down = 1; down < across.levels.length; down += 1) {
    for (let right = 1; right < over.levels.length; right += 1) {
      crossings.push([down, right])
    }
  }
  await Promise.all(
    crossings.map(async ([down, right]) => {
      const used = [...rows.slice(0, down), ...cols.slice(0, right)]
      // Only the groups on screen: those under what is open, and of a cut level those that are shown.
      const only = (one, depth) => (one.cut ? or(...one.levels[depth].map((node) => node.domain)) : depth > 1 ? or(...one.levels[depth - 1].filter((node) => node.open).map((node) => node.domain)) : [])
      const got = await ask({ domain: and(domain, only(across, down), only(over, right)), groupby: used.map((one) => one.text), aggregates })
      for (const row of got.groups) {
        const keys = used.map((one, at) => groupOf(row[at], one).key)
        cells.set(`${JSON.stringify(keys.slice(0, down))}|${JSON.stringify(keys.slice(down))}`, row.slice(used.length))
      }
    }),
  )
  return { row: across.root, column: over.root, cells, cut: across.cut || over.cut, most: { rows: MOST_ROWS, columns: MOST_COLUMNS } }
}

// Reads the table. `opened`: for the key of a row or a column, whether the person opened or closed
// it. The answer: { row, column: the trees' roots, cells: Map of cellKey -> numbers, cut }. Every level and crossing is
// asked in one pass over the records where it can be (grouping sets), and level by level where not: too many lines, or a
// grouping by a list of links, which the server refuses to put in a set.
export async function readPivot(ask, domain, pivot, opened) {
  const whole = await attemptOneGo(ask, domain, pivot, opened)
  return whole || readByLevels(ask, domain, pivot, opened)
}

// The rows of the table from top to bottom: the whole first, each group's own under it, sorted
// by one column's number where `sort` asks for it ({ column: its key, measure: index, desc }).
export function rowsOf(root, cells, sort) {
  const out = []
  const value = (node) => {
    const found = cells.get(`${node.key}|${sort.column}`)
    return (found && found[sort.measure]) || 0
  }
  const walk = (node) => {
    out.push(node)
    const children = sort ? [...node.children].sort((one, other) => (sort.desc ? value(other) - value(one) : value(one) - value(other))) : node.children
    children.forEach(walk)
  }
  walk(root)
  return out
}

// The columns that hold numbers, left to right, and the lines of headings above them: each
// heading { node, span, down }. The whole has a column of its own at the end when it is opened.
export function columnsOf(root) {
  const leaves = (node) => (node.children.length ? node.children.flatMap(leaves) : [node])
  const depthOf = (node) => (node.children.length ? 1 + Math.max(...node.children.map(depthOf)) : 0)
  const depth = depthOf(root)
  const columns = root.children.length ? [...leaves(root), root] : [root]
  const lines = []
  let level = root.children
  for (let at = 1; at <= depth; at += 1) {
    lines.push(level.map((node) => ({ node, span: leaves(node).length, down: node.children.length ? 1 : depth - at + 1 })))
    level = level.flatMap((node) => node.children)
  }
  return { columns, lines, depth }
}

// How strong a cell is shaded: its share of the largest number of that measure among the cells
// that are no totals, 0 to 1.
export function shadesOf(rows, columns, cells, measures) {
  const inner = columns.filter((column) => column.depth > 0 || columns.length === 1)
  const most = measures.map((_, index) =>
    Math.max(0, ...rows.filter((row) => row.depth > 0 && !row.children.length).flatMap((row) => inner.map((column) => Math.abs((cells.get(cellKey(row, column)) || [])[index] || 0)))),
  )
  return (row, column, index) => {
    if (!row.depth || row.children.length || !inner.includes(column) || !most[index]) {
      return 0
    }
    return Math.abs((cells.get(cellKey(row, column)) || [])[index] || 0) / most[index]
  }
}
