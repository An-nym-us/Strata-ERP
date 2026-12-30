// Where things are on a screen: naming an element of a view the way the server finds it again (Changes.h), and what may be
// put where.
import { walk } from '@client/views/xml.js'

const PLAIN = /^[\w.-]+$/u
const TAGS = ['box', 'field', 'group', 'page', 'button', 'notebook', 'separator', 'sheet', 'header', 'form', 'list', 'graph', 'pivot', 'calendar', 'gantt', 'kanban', 'card', 'footer', 'search', 'filter', 'document', 'title', 'p']

// Whether a view is a printed document, where the columns of a table are arranged like all else.
export const isPaper = (arch) => arch.tag === 'document'

// The lists of lines within a view, each with the field that holds it and its columns: they are named by that field, so that another
// table an app puts before it takes nothing from them. On paper columns go by their number alone.
const tablesIn = (arch) =>
  (isPaper(arch) ? [] : [arch, ...walk(arch)])
    .filter((node) => node.tag === 'field' && node.attrs.name)
    .flatMap((field) => field.children.filter((child) => child.tag === 'list').map((list) => ({ lines: field.attrs.name, list, columns: list.children.filter((child) => child.tag === 'field') })))

// Every element of the view that is its own; what is written inside a field is another model's, and is never picked but on paper and
// for the columns of the lines on a form.
const outer = (arch) => [arch, ...walk(arch, isPaper(arch) ? [] : ['field'])]
function elements(arch) {
  const tables = new Map()
  if (arch.tag === 'form') {
    tablesIn(arch).forEach(({ list, columns }) => tables.set(list, [list, ...columns]))
  }
  return outer(arch).flatMap((node) => [node, ...(node.children || []).filter((child) => node.tag === 'field' && tables.has(child)).flatMap((list) => tables.get(list))])
}
// Once it is published, the name of a button of Studio's is the number of the window it opens, and changes with it; its id lasts.
const lastingName = (node) => (node.tag === 'button' && /^studio_[\w.-]+$/u.test(node.attrs.id || '') ? node.attrs.id : '')
export const isStudios = (node) => Boolean(lastingName(node))
const nameOf = (node) => lastingName(node) || (PLAIN.test(node.attrs.name || '') ? node.attrs.name : '')
// What an element is called in a place: its tag, but "box" for the box of smart buttons, a <div> an app gives this name.
export const tagOf = (node) => (node.tag === 'div' && node.attrs.name === 'button_box' ? 'box' : node.tag)
function alike(arch, tag, name, lines) {
  if (lines) {
    return tablesIn(arch).filter((one) => one.lines === lines).flatMap(({ list, columns }) => (tag === 'list' ? [list] : columns.filter((node) => node.attrs.name === name)))
  }
  return [arch, ...walk(arch)].filter((node) => tagOf(node) === tag && (!name || node.attrs.name === name || lastingName(node) === name))
}

// { tag, name, nth } of an element, null for one that cannot be named (an app's own HTML). `lines`: of a column, and of the list it is
// in, the field that holds the lines.
export function placeOf(arch, node) {
  const tag = node && tagOf(node)
  if (!TAGS.includes(tag)) {
    return null
  }
  const name = tag === 'box' ? '' : nameOf(node)
  const table = ['field', 'list'].includes(tag) && tablesIn(arch).find(({ list, columns }) => (tag === 'list' ? list === node : columns.includes(node)))
  const lines = table ? table.lines : ''
  const nth = alike(arch, tag, name, lines).indexOf(node) + 1
  return nth ? { tag, ...(name ? { name } : {}), ...(lines ? { lines } : {}), nth } : null
}

// Whether something put there is within the target, and not beside it.
export const isWithin = (where) => where === 'inside' || where === 'first'

export const nodeAt = (arch, place) => (place ? alike(arch, place.tag, place.name, place.lines)[place.nth - 1] || null : null)

// A place as one text, whatever order its parts came in. `within`: of a home alone, the key of the new table a column came with.
export const keyOf = (place) => (place ? `${place.tag}|${place.name || ''}|${place.nth}${place.lines ? `|of ${place.lines}` : ''}${place.added ? '|added' : ''}${place.within ? `|in ${place.within}` : ''}` : '')

export const samePlace = (one, other) => Boolean(one && other) && keyOf(one) === keyOf(other)

// The view without what the engine put into it by itself: a smart button for every link to the record (views/LinkedButtons.h)
// stands in no view, so there is no place on it that could be changed.
export const withoutMade = (node) => (node.children ? { ...node, children: node.children.filter((child) => !child.attrs?.made).map(withoutMade) } : node)

// Each element's parent, by the element.
export function parentsOf(arch) {
  const parents = new Map()
  const all = elements(arch)
  for (const node of all) {
    for (const child of node.children) {
      if (node.tag !== 'field' || isPaper(arch) || all.includes(child)) {
        parents.set(child, node)
      }
    }
  }
  return parents
}

// What can be picked on a view, in its order: [{ node, depth }]; depth: in how many of the others it stands. The list in a table is
// left out: it is picked as the table.
export function pickable(arch) {
  const parents = parentsOf(arch)
  const depths = new Map()
  for (const node of elements(arch).filter((one) => placeOf(arch, one) && !(one.tag === 'list' && parents.has(one)))) {
    let holder = parents.get(node)
    while (holder && !depths.has(holder)) {
      holder = parents.get(holder)
    }
    depths.set(node, holder ? depths.get(holder) + 1 : 0)
  }
  return [...depths].map(([node, depth]) => ({ node, depth }))
}

const ROWS = ['header', 'box', 'notebook', 'list', 'footer', 'title']
// Whether what is in `holder` stands side by side, `node` with it: on paper facts do, and the fields of a form's group do not.
export const isRow = (arch, holder, node) => ROWS.includes(tagOf(holder)) || (node.tag === 'group' && holder.tag === 'group') || (holder.tag === 'group' && isPaper(arch) && holder.attrs.class !== 'totals')

export const holdsGroups = (node) => node.tag === 'group' && node.children.some((child) => child.tag === 'group')

// A smart button opens what belongs to the record, and has a box of its own.
const isSmart = (button) => (button.attrs.class || '').split(' ').includes('oe_stat_button') || button.attrs.type === 'linked'

// What an element may be dragged into. A bar of steps says where the record is: that stands in the bar at the top, and nothing else does.
const isSteps = (field) => field.attrs.widget === 'statusbar'
export function mayHold(container, moved) {
  switch (moved.tag) {
    case 'field':
      if (isSteps(moved)) {
        return container.tag === 'header'
      }
      return ['page', 'list', 'card', 'footer', 'search'].includes(container.tag) || (container.tag === 'group' && !holdsGroups(container))
    case 'separator':
      return container.tag === 'page' || (container.tag === 'group' && !holdsGroups(container))
    case 'group':
      return container.tag === 'page' || container.tag === 'sheet' || (container.tag === 'group' && (holdsGroups(container) || !container.children.length))
    case 'filter':
      return container.tag === 'search' || container.tag === 'group'
    case 'button':
      return isSmart(moved) ? tagOf(container) === 'box' : container.tag === 'header'
    case 'page':
      return container.tag === 'notebook'
    case 'notebook':
      return container.tag === 'sheet' || container.tag === 'form'
    default:
      return false
  }
}

// A field that is printed as a table: its lines, with the columns of the list in it.
export const isTable = (node) => node.tag === 'field' && Boolean(node.columns || node.children.some((child) => child.tag === 'list'))

// The same for paper, where anything else would vanish without a word (Paper.cpp).
function holdsOnPaper(container, moved) {
  const isFact = moved.tag === 'field' && !isTable(moved)
  switch (container.tag) {
    case 'document':
      return ['title', 'group', 'field', 'p'].includes(moved.tag)
    case 'group':
      return isFact
    case 'title':
      return isFact && !moved.attrs.domain // it would be printed whatever its condition says
    default:
      return false
  }
}
// What tells of this view what may be dragged into what: (container, moved) -> yes or no. A column stays in its table, and nothing else
// comes into it: a new one says by `into` which list it is for.
export function holdsIn(arch) {
  const parents = parentsOf(arch)
  const isInTable = (list) => list?.tag === 'list' && parents.has(list)
  const holds = isPaper(arch) ? holdsOnPaper : mayHold
  return (container, moved) => {
    const list = moved.into || (isInTable(parents.get(moved)) ? parents.get(moved) : null)
    return list ? container === list : !isInTable(container) && holds(container, moved)
  }
}

// Every field the screen shows, by name; those of its lines are other records'.
export const fieldsOn = (arch) => new Set(outer(arch).filter((node) => node.tag === 'field').map((node) => node.attrs.name))

// Which of a search's three lists an element is in: the fields typed words are looked for in, the filters, the groupings.
export const searchList = (node) => (node.tag === 'filter' && /group_by/u.test(node.attrs.context || '') ? 'group' : node.tag)

// Whether an element can be taken up at all: not where an app wrote HTML of its own round it.
export const movable = (parents, node, holds = mayHold) => Boolean(parents.get(node)) && holds(parents.get(node), node)

export const isInside = (parents, node, holder) => {
  for (let at = node; at; at = parents.get(at)) {
    if (at === holder) {
      return true
    }
  }
  return false
}
