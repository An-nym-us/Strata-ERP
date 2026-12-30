// Where things are on a screen: naming an element of a view the way the server finds it again (Changes.h), and what may be
// put where.
import { walk } from '@client/views/xml.js'

const PLAIN = /^[\w.-]+$/u
const TAGS = ['field', 'group', 'page', 'button', 'notebook', 'separator', 'sheet', 'header', 'form', 'list', 'graph', 'pivot', 'calendar', 'gantt', 'kanban', 'card', 'footer', 'search', 'filter']

// Every element of the view that is its own; what is written inside a field is another model's, and is never picked.
const elements = (arch) => [arch, ...walk(arch, ['field'])]
const nameOf = (node) => (PLAIN.test(node.attrs.name || '') ? node.attrs.name : '')
const alike = (arch, tag, name) => [arch, ...walk(arch)].filter((node) => node.tag === tag && (!name || node.attrs.name === name))

// { tag, name, nth } of an element, null for one that cannot be named (an app's own HTML).
export function placeOf(arch, node) {
  if (!node || !TAGS.includes(node.tag)) {
    return null
  }
  const name = nameOf(node)
  const nth = alike(arch, node.tag, name).indexOf(node) + 1
  return nth ? { tag: node.tag, ...(name ? { name } : {}), nth } : null
}

export const nodeAt = (arch, place) => (place ? alike(arch, place.tag, place.name)[place.nth - 1] || null : null)

// A place as one text, whatever order its parts came in.
export const keyOf = (place) => (place ? `${place.tag}|${place.name || ''}|${place.nth}${place.added ? '|added' : ''}` : '')

export const samePlace = (one, other) => Boolean(one && other) && keyOf(one) === keyOf(other)

// The view without what the engine put into it by itself: a smart button for every link to the record (views/LinkedButtons.h)
// stands in no view, so there is no place on it that could be changed.
export const withoutMade = (node) => (node.children ? { ...node, children: node.children.filter((child) => !child.attrs?.made).map(withoutMade) } : node)

// Each element's parent, by the element.
export function parentsOf(arch) {
  const parents = new Map()
  for (const node of elements(arch)) {
    if (node.tag !== 'field') {
      for (const child of node.children) {
        parents.set(child, node)
      }
    }
  }
  return parents
}

export const holdsGroups = (node) => node.tag === 'group' && node.children.some((child) => child.tag === 'group')

// What an element may be dragged into.
export function mayHold(container, moved) {
  switch (moved.tag) {
    case 'field':
      return ['page', 'list', 'card', 'footer', 'search'].includes(container.tag) || (container.tag === 'group' && !holdsGroups(container))
    case 'separator':
      return container.tag === 'page' || (container.tag === 'group' && !holdsGroups(container))
    case 'group':
      return container.tag === 'page' || container.tag === 'sheet' || (container.tag === 'group' && (holdsGroups(container) || !container.children.length))
    case 'filter':
      return container.tag === 'search' || container.tag === 'group'
    case 'button':
      return container.tag === 'header'
    case 'page':
      return container.tag === 'notebook'
    case 'notebook':
      return container.tag === 'sheet' || container.tag === 'form'
    default:
      return false
  }
}

// Every field the screen shows, by name.
export const fieldsOn = (arch) => new Set(elements(arch).filter((node) => node.tag === 'field').map((node) => node.attrs.name))

// Which of a search's three lists an element is in: the fields typed words are looked for in, the filters, the groupings.
export const searchList = (node) => (node.tag === 'filter' && /group_by/u.test(node.attrs.context || '') ? 'group' : node.tag)

// Whether an element can be taken up at all: not where an app wrote HTML of its own round it.
export const movable = (parents, node) => Boolean(parents.get(node)) && mayHold(parents.get(node), node)

export const isInside = (parents, node, holder) => {
  for (let at = node; at; at = parents.get(at)) {
    if (at === holder) {
      return true
    }
  }
  return false
}
