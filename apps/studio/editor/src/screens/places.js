// Where things are on a screen: naming an element of a view the way the server finds it again (Changes.h), and what may be
// put where.
import { walk } from '@client/views/xml.js'
import { WORDED } from './runs.js'

const PLAIN = /^[\w.-]+$/u
const TAGS = ['box', 'field', 'group', 'page', 'button', 'notebook', 'separator', 'sheet', 'header', 'form', 'list', 'graph', 'pivot', 'calendar', 'gantt', 'kanban', 'card', 'footer', 'search', 'filter', 'document', 'title', 'hr', 'pagebreak', ...WORDED]

// Whether a view is a printed document, where the columns of a table are arranged like all else.
export const isPaper = (arch) => arch.tag === 'document'

// The buttons of a list that have a name, in its rows and in the bar at its top.
const isNamedButton = (node) => node.tag === 'button' && PLAIN.test(node.attrs.name || '')
const buttonsOf = (list) => list.children.flatMap((child) => (child.tag === 'header' ? child.children : [child])).filter(isNamedButton)
// The lists of lines within a view, each with the field that holds it, its columns and its buttons: they are named by that field, so that
// another table an app puts before it takes nothing from them. On paper columns go by their number alone.
const tablesIn = (arch) =>
  (isPaper(arch) ? [] : [arch, ...walk(arch)])
    .filter((node) => node.tag === 'field' && node.attrs.name)
    .flatMap((field) => field.children.filter((child) => child.tag === 'list').map((list) => ({ lines: field.attrs.name, list, columns: list.children.filter((child) => child.tag === 'field'), buttons: buttonsOf(list) })))

// Every element of the view that is its own; what is written inside a field is another model's, and is never picked but on paper and
// for the columns and the buttons of the lines on a form. On paper a sentence is one thing with the fields in it.
const outer = (arch) => [arch, ...walk(arch, isPaper(arch) ? WORDED : ['field'])]
function elements(arch) {
  const tables = new Map()
  if (arch.tag === 'form') {
    tablesIn(arch).forEach(({ list, columns, buttons }) => tables.set(list, [list, ...walk(list, ['field']).filter((node) => node.tag === 'header' || columns.includes(node) || buttons.includes(node))]))
  }
  return outer(arch).flatMap((node) => [node, ...(node.children || []).filter((child) => node.tag === 'field' && tables.has(child)).flatMap((list) => tables.get(list))])
}
// Once it is published, the name of a button of Studio's is the number of the window it opens, and changes with it; its id lasts.
const lastingName = (node) => (node.tag === 'button' && /^studio_[\w.-]+$/u.test(node.attrs.id || '') ? node.attrs.id : '')
export const isStudios = (node) => Boolean(lastingName(node))
const nameOf = (node) => lastingName(node) || (PLAIN.test(node.attrs.name || '') ? node.attrs.name : '')
// What an element is called in a place: its tag, but "box" for the box of smart buttons, a <div> an app gives this name.
export const tagOf = (node) => (node.tag === 'div' && node.attrs.name === 'button_box' ? 'box' : node.tag)
// Whether the engine put an element there by itself (withoutMade).
export const isMade = (node) => Boolean(node.attrs?.made)
// The server counts without what the engine makes: a button of those goes by its name alone, and their box by nothing.
function alike(arch, tag, name, lines) {
  if (lines) {
    return tablesIn(arch).filter((one) => one.lines === lines).flatMap(({ list, columns, buttons }) => (tag === 'list' ? [list] : (tag === 'button' ? buttons : columns).filter((node) => node.attrs.name === name)))
  }
  return [arch, ...walk(arch)].filter((node) => tagOf(node) === tag && (name ? node.attrs.name === name || lastingName(node) === name : !isMade(node)))
}

// { tag, name, nth } of an element, null for one that cannot be named (an app's own HTML). `lines`: of a column, of a button of the
// lines, and of the list they are in, the field that holds the lines. The bar at the top of such a list is no place.
export function placeOf(arch, node) {
  const tag = node && tagOf(node)
  if (!TAGS.includes(tag)) {
    return null
  }
  const name = tag === 'box' ? '' : nameOf(node)
  const tables = ['field', 'list', 'button', 'header'].includes(tag) ? tablesIn(arch) : []
  if (tag === 'header' && tables.some(({ list }) => list.children.includes(node))) {
    return null
  }
  const table = tables.find(({ list, columns, buttons }) => list === node || columns.includes(node) || buttons.includes(node))
  const lines = table ? table.lines : ''
  const nth = alike(arch, tag, name, lines).indexOf(node) + 1
  return nth ? { tag, ...(name ? { name } : {}), ...(lines ? { lines } : {}), nth } : null
}

// The same, also of the messages and activities of a record. Nobody picks those or puts anything beside them: where they stand is a choice
// for the whole form (Messages.vue), and only the changes that say so name them.
export const placeOrMessages = (arch, node) => (node?.tag === 'chatter' ? { tag: 'chatter', nth: alike(arch, 'chatter').indexOf(node) + 1 } : placeOf(arch, node))

// Whether something put there is within the target, and not beside it.
export const isWithin = (where) => where === 'inside' || where === 'first'

export const nodeAt = (arch, place) => (place ? alike(arch, place.tag, place.name, place.lines)[place.nth - 1] || null : null)

// A place as one text, whatever order its parts came in. `within`: of a home alone, the key of the new table a column came with.
export const keyOf = (place) => (place ? `${place.tag}|${place.name || ''}|${place.nth}${place.lines ? `|of ${place.lines}` : ''}${place.added ? '|added' : ''}${place.within ? `|in ${place.within}` : ''}` : '')

export const samePlace = (one, other) => Boolean(one && other) && keyOf(one) === keyOf(other)

// The view without what the engine put into it by itself: a smart button for every link to the record (views/LinkedButtons.cpp) stands in
// no view. Those of them stay that can be arranged, by their names (`keeps`): a change names one before it says anything of it
// (arranged in placing.js). `isBoxMade`: the box they are in is the engine's too, and is no place either.
export function withoutMade(node, keeps = new Set(), isBoxMade = false) {
  if (!node.children) {
    return node
  }
  const isOwnBox = isBoxMade && tagOf(node) === 'box'
  const children = node.children.filter((child) => !isMade(child) || keeps.has(child.attrs.name)).map((child) => withoutMade(child, keeps, isBoxMade && node.tag !== 'field'))
  return { ...node, attrs: isOwnBox ? { ...node.attrs, made: '1' } : node.attrs, children: children.filter((child) => !(isMade(child) && tagOf(child) === 'box' && !child.children.length)) }
}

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
const isPlainGroup = (node) => node.tag === 'group' && !holdsGroups(node)

// A smart button opens what belongs to the record, and has a box of its own.
const isSmart = (button) => (button.attrs.class || '').split(' ').includes('oe_stat_button') || button.attrs.type === 'linked'

// What an element may be dragged into. A bar of steps says where the record is: that stands in the bar at the top, and nothing else does. A
// second one has a row of its own under that, into which nothing is dragged.
export const isSteps = (node) => node.tag === 'field' && node.attrs.widget === 'statusbar'
export const STEPS_ROW = 'studio_steps'
export function mayHold(container, moved) {
  if (container.attrs?.name === STEPS_ROW) {
    return false
  }
  switch (moved.tag) {
    case 'field':
      if (isSteps(moved)) {
        return container.tag === 'header'
      }
      return ['page', 'list', 'card', 'footer', 'search'].includes(container.tag) || isPlainGroup(container)
    case 'separator':
      return ['page', 'search'].includes(container.tag) || isPlainGroup(container)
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

// How a field is drawn that is a code to scan, 'barcode' or 'qrcode', else ''. `code`: of a new one that has no attributes yet.
export const codeOf = (node) => (['barcode', 'qrcode'].includes(node.attrs?.widget || node.code) ? node.attrs?.widget || node.code : '')

// The same for paper, where anything else would vanish without a word (Paper.cpp).
function holdsOnPaper(container, moved) {
  const isFact = moved.tag === 'field' && !isTable(moved)
  switch (container.tag) {
    case 'document':
      return ['title', 'group', 'field', 'hr', 'pagebreak', ...WORDED].includes(moved.tag)
    case 'group':
      return isFact && !codeOf(moved)
    case 'title':
      return isFact && !moved.attrs.domain && codeOf(moved) !== 'qrcode' // it would be printed whatever its condition says
    default:
      return false
  }
}
// What tells of this view what may be dragged into what: (container, moved) -> yes or no. A column and a button of the lines stay where
// they are in their table, and nothing else comes into it: a new column says by `into` which list it is for.
export function holdsIn(arch) {
  const parents = parentsOf(arch)
  const isList = (node) => node?.tag === 'list' && parents.has(node)
  const isInTable = (holder) => isList(holder) || (holder?.tag === 'header' && isList(parents.get(holder)))
  const holds = isPaper(arch) ? holdsOnPaper : mayHold
  return (container, moved) => {
    const own = moved.into || (isInTable(parents.get(moved)) ? parents.get(moved) : null)
    return own ? container === own : !isInTable(container) && holds(container, moved)
  }
}

// Every field the screen shows, by name; those of its lines are other records'.
export const fieldsOn = (arch) => new Set(outer(arch).filter((node) => node.tag === 'field').map((node) => node.attrs.name))

// Which of a search's three lists an element is in: the fields typed words are looked for in, the filters with the lines between them,
// the groupings.
export const searchList = (node) => (node.tag === 'filter' && /group_by/u.test(node.attrs.context || '') ? 'group' : node.tag === 'separator' ? 'filter' : node.tag)
// What a new filter says of itself, as the client reads it: what it groups by, or the day it goes by and how far it reaches.
export function filterAttrs(element) {
  const { date, months, years } = element
  return {
    ...(element.group_by ? { context: `{'group_by': '${element.group_by}'}` } : {}),
    ...(date ? { date, start_month: `${months[0]}`, end_month: `${months[1]}`, start_year: `${years[0]}`, end_year: `${years[1]}` } : {}),
  }
}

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
