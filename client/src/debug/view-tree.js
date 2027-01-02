// What a view's XML looks like as a tree for debug mode: the rows to draw with the paths
// unfolded, where a search text is found, and the XPath an app would write to change an
// element. No screen and no server: ViewTree.vue draws what these functions give.
import { parseXml } from '../views/xml.js'
import { OWN, splitMarks } from './view-marks.js'

// A row path begins at the one outermost element, "0"; each step is the child's place in
// the parser's children list, text between elements included.
const ROOT_PATH = '0'

// Reads the XML text of a view into a tree, or says why it cannot be read.
export function readViewTree(text) {
  const source = String(text ?? '')
  if (!source.trim()) {
    return { root: null, problem: 'The view is empty.' }
  }
  try {
    return { root: splitMarks(parseXml(source)), problem: '' }
  } catch (error) {
    return { root: null, problem: String(error.message) }
  }
}

// Whether a parsed child becomes a row: an element, or text that has something in it.
function isRowChild(child) {
  return Boolean(child && (child.tag || (typeof child.text === 'string' && child.text.trim() !== '')))
}

// The paths that hold the search text in a tag, an attribute's name or value, or text,
// in document order and whatever the case of either.
export function findRows(root, search) {
  const needle = String(search ?? '').trim().toLowerCase()
  if (!root || !needle) {
    return []
  }
  const paths = []
  const stack = [{ node: root, path: ROOT_PATH }]
  while (stack.length) {
    const { node, path } = stack.pop()
    if (!node.tag) {
      if (String(node.text).toLowerCase().includes(needle)) {
        paths.push(path)
      }
      continue
    }
    const attrs = Object.entries(node.attrs || {})
    const holdsSearch =
      node.tag.toLowerCase().includes(needle) ||
      attrs.some(([name, value]) => name.toLowerCase().includes(needle) || String(value).toLowerCase().includes(needle))
    if (holdsSearch) {
      paths.push(path)
    }
    const children = node.children || []
    for (let at = children.length - 1; at >= 0; at -= 1) {
      if (isRowChild(children[at])) {
        stack.push({ node: children[at], path: `${path}/${at}` })
      }
    }
  }
  return paths
}

// The rows to draw, top to bottom: only elements whose ancestors are unfolded, with the
// text between elements as rows of their own at the next depth, so an element holding only
// text still folds. `open` holds the paths that are unfolded.
export function treeRows(root, open, search) {
  if (!root) {
    return []
  }
  const unfolded = open || new Set()
  const found = new Set(findRows(root, search))
  const rows = []
  const stack = [{ node: root, path: ROOT_PATH, depth: 0 }]
  while (stack.length) {
    const { node, path, depth } = stack.pop()
    if (!node.tag) {
      rows.push({ path, depth, tag: '', attrs: [], text: node.text, folds: false, isOpen: false, found: found.has(path) })
      continue
    }
    const children = node.children || []
    const folds = children.some(isRowChild)
    const isOpen = folds && unfolded.has(path)
    rows.push({ path, depth, tag: node.tag, attrs: Object.entries(node.attrs || {}), text: '', folds, isOpen, found: found.has(path), ...(node.marks ? { marks: node.marks } : {}) })
    if (isOpen) {
      for (let at = children.length - 1; at >= 0; at -= 1) {
        if (isRowChild(children[at])) {
          stack.push({ node: children[at], path: `${path}/${at}`, depth: depth + 1 })
        }
      }
    }
  }
  return rows
}

// The paths to unfold to show the row at `path`, outermost first; the row itself is not one.
export function pathsAbove(path) {
  const parts = String(path ?? '').split('/').filter(Boolean)
  const above = []
  for (let at = 1; at < parts.length; at += 1) {
    above.push(parts.slice(0, at).join('/'))
  }
  return above
}

// The paths of elements that have something to fold, at most `deepest` levels down.
function foldablePaths(root, deepest = Infinity) {
  if (!root) {
    return []
  }
  const paths = []
  const stack = [{ node: root, path: ROOT_PATH, depth: 0 }]
  while (stack.length) {
    const { node, path, depth } = stack.pop()
    const children = node.children || []
    if (!children.some(isRowChild)) {
      continue
    }
    paths.push(path)
    if (depth < deepest) {
      for (let at = children.length - 1; at >= 0; at -= 1) {
        if (children[at].tag) {
          stack.push({ node: children[at], path: `${path}/${at}`, depth: depth + 1 })
        }
      }
    }
  }
  return paths
}

// The paths of the elements that were changed on the screen itself.
function ownPaths(node, path = ROOT_PATH) {
  const mine = node.marks && [node.marks.from, ...node.marks.changed].some(({ view }) => view === OWN) ? [path] : []
  return mine.concat(...(node.children || []).map((child, at) => (child.tag ? ownPaths(child, `${path}/${at}`) : [])))
}

// The paths unfolded when a view is first shown: its two outermost levels that can fold, and what hides a change made on the
// screen itself.
export function initiallyOpen(root) {
  return new Set([...foldablePaths(root, 1), ...(root ? ownPaths(root) : []).flatMap(pathsAbove)])
}

// Every path that can be unfolded, for "unfold all".
export function allFoldPaths(root) {
  return foldablePaths(root)
}

// The node at a row path, with its ancestors from the outermost element down to its parent.
function locateNode(root, path) {
  if (!root) {
    return null
  }
  const parts = String(path ?? '').split('/')
  if (parts[0] !== ROOT_PATH) {
    return null
  }
  let node = root
  const ancestors = []
  for (let at = 1; at < parts.length; at += 1) {
    if (!/^\d+$/u.test(parts[at])) {
      return null
    }
    const index = Number(parts[at])
    const children = node.children || []
    if (index >= children.length) {
      return null
    }
    ancestors.push(node)
    node = children[index]
  }
  return { node, ancestors }
}

// The element or text at a row path, or null.
export const nodeAt = (root, path) => (locateNode(root, path) || { node: null }).node

// How many elements of each tag hold each name, to tell a name used once from one shared.
function countNames(root) {
  const counts = new Map()
  const stack = [root]
  while (stack.length) {
    const node = stack.pop()
    const name = node.attrs ? node.attrs.name : undefined
    if (typeof name === 'string' && name !== '') {
      if (!counts.has(node.tag)) {
        counts.set(node.tag, new Map())
      }
      const byTag = counts.get(node.tag)
      byTag.set(name, (byTag.get(name) || 0) + 1)
    }
    for (const child of node.children || []) {
      if (child.tag) {
        stack.push(child)
      }
    }
  }
  return counts
}

// The name an element can be found by: present, used by no other of its tag, and writable
// inside a quoted XPath predicate (a name with both quotes has to be reached by place).
function usableName(node, counts) {
  const name = node && node.attrs ? node.attrs.name : undefined
  if (typeof name !== 'string' || name === '') {
    return null
  }
  if (name.includes("'") && name.includes('"')) {
    return null
  }
  const byTag = counts.get(node.tag)
  return byTag.get(name) === 1 ? name : null
}

// An XPath that finds an element by its unique name, using whichever quote its name lacks.
function namedPredicate(tag, name) {
  const quote = name.includes("'") ? '"' : "'"
  return `//${tag}[@name=${quote}${name}${quote}]`
}

// One XPath step down to a child: its tag, and its place when siblings share that tag.
function stepFromParent(parent, node) {
  const siblings = (parent.children || []).filter((child) => child.tag === node.tag)
  return siblings.length > 1 ? `${node.tag}[${siblings.indexOf(node) + 1}]` : node.tag
}

// The XPath steps from `anchor` down through `nodes`, ending at the target element.
function stepsDown(anchor, nodes) {
  const steps = []
  let parent = anchor
  for (const node of nodes) {
    steps.push(stepFromParent(parent, node))
    parent = node
  }
  return steps
}

// The XPath an app would write to change an element: by its own name when only one element
// of its tag has it, else by the nearest such named element above it and the steps down,
// else from the outermost element by place. An ancestor is an anchor only when its name is
// unique for its tag, and a step has a place predicate only where same-tag siblings exist.
export function xpathOf(root, path) {
  const found = locateNode(root, path)
  if (!found || !found.node || !found.node.tag) {
    return ''
  }
  const target = found.node
  const {ancestors} = found
  const counts = countNames(root)
  const ownName = usableName(target, counts)
  if (ownName !== null) {
    return namedPredicate(target.tag, ownName)
  }
  for (let at = ancestors.length - 1; at >= 0; at -= 1) {
    const anchor = ancestors[at]
    const anchorName = usableName(anchor, counts)
    if (anchorName === null) {
      continue
    }
    const below = ancestors.slice(at + 1).concat([target])
    return [namedPredicate(anchor.tag, anchorName), ...stepsDown(anchor, below)].join('/')
  }
  const chain = ancestors.concat([target])
  return `/${[chain[0].tag, ...stepsDown(chain[0], chain.slice(1))].join('/')}`
}

// The elements a change is most often made to, those that have a name and the large parts of a form, as an XPath names them:
// [{ word, hint }] for the editor to offer.
export function anchorsOf(root) {
  const found = []
  const left = [[root, ROOT_PATH]]
  while (left.length) {
    const [node, path] = left.pop()
    if (node.attrs.name || ['sheet', 'header', 'notebook'].includes(node.tag)) {
      found.push({ word: xpathOf(root, path), hint: node.attrs.string || '' })
    }
    for (let at = node.children.length - 1; at >= 0; at -= 1) {
      if (node.children[at].tag) {
        left.push([node.children[at], `${path}/${at}`])
      }
    }
  }
  return found
}
