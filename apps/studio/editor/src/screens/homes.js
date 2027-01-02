// Where the elements of a screen are while changes are made to it. An element without a name is known by its number among those
// of its kind, and every move changes the numbers. So the editor knows each by its home, which never changes: its place on the
// screen as the apps ship it, or for one that was added its name and `added`. The server takes places as the changes before
// each left them: `asWritten` makes those of homes, `asHomes` homes of those.
import { mainAttrs } from './buttons.js'
import { filterAttrs, isMade, isPaper, isWithin, keyOf, nodeAt, placeOrMessages as placeOf, tagOf } from './places.js'
import { fieldNodes, saidBy } from './runs.js'

// A copy to move about in; each element remembers the one it was made of.
function twinOf(node, parent = null) {
  const twin = { ...node, parent, madeOf: node }
  twin.children = (node.children || []).map((child) => (child.tag ? twinOf(child, twin) : child))
  return twin
}
const insidesOf = (node) => [node, ...(node.children || []).filter((child) => child.tag).flatMap(insidesOf)]

// The end of what a view puts into an element: the engine puts its own smart buttons after that.
function endOf(holder) {
  const engines = holder.children.findIndex((child) => child.tag === 'button' && isMade(child))
  return engines < 0 ? holder.children.length : engines
}
function putAt(node, where, target) {
  const holder = isWithin(where) ? target : target.parent
  const first = holder.children.findIndex((child) => child.tag)
  const at = where === 'first' && first >= 0 ? first : isWithin(where) ? endOf(holder) : holder.children.indexOf(target) + (where === 'after' ? 1 : 0)
  holder.children.splice(at, 0, node)
  node.parent = holder
}
function takeOut(node) {
  node.parent.children.splice(node.parent.children.indexOf(node), 1)
}

// A smart button the engine made, once a change names it: it is the same one, and stands where a view has it.
function nameMade(screen, { name, does }) {
  const found = does === 'counts' && insidesOf(screen).find((node) => node.tag === 'button' && isMade(node) && node.attrs.name === name)
  if (!found) {
    return null
  }
  takeOut(found)
  found.attrs = { ...found.attrs, made: '', class: 'oe_stat_button' }
  return found
}
// A new box takes the place of the engine's, with what is left in that.
function takeBoxOver(screen, box) {
  const engines = insidesOf(screen).find((node) => tagOf(node) === 'box' && isMade(node))
  if (engines) {
    takeOut(engines)
    box.children = engines.children.map((child) => Object.assign(child, { parent: box }))
  }
}

// The list a new table brings along, with its columns. Each is known by the table it came with.
function listOf(columns, table) {
  const within = keyOf(table.added)
  const list = { tag: 'list', attrs: {}, parent: table, added: { tag: 'list', nth: 1, added: true, within } }
  list.children = columns.map((name) => ({ tag: 'field', attrs: { name }, children: [], parent: list, added: { tag: 'field', name, nth: 1, added: true, within } }))
  return list
}

// The field whose lines a list on a screen holds, '' for a list that is the screen itself, and on paper.
const linesOf = (screen, list) => (list.tag === 'list' && list.parent?.tag === 'field' && !isPaper(screen) ? list.parent.attrs.name : '')

// A new element as it comes onto the screen in this holder, with its home.
function newIn(screen, element, holder) {
  const { tag, name, columns } = element
  const lines = linesOf(screen, holder)
  const nth = insidesOf(screen).filter(({ added }) => added && !added.within && added.tag === tag && added.name === name && (added.lines || '') === lines).length + 1
  // Words on paper are a paragraph, or what else they say they are; their home stays when they become something else.
  const made = { ...(tag === 'box' ? { tag: 'div', attrs: { name: 'button_box' } } : { tag: element.as || tag, attrs: { name, ...filterAttrs(element) } }), children: [], added: { tag, name, ...(lines ? { lines } : {}), nth, added: true } }
  made.children = columns ? [listOf(columns, made)] : element.runs ? fieldNodes(element.runs, made) : []
  if (tag === 'box') {
    takeBoxOver(screen, made)
  }
  return made
}

// Does a change as the server does (Changes.h); it gives the element it is about. What cannot be done the server refuses, so
// here it is left as it was.
function doIt(screen, change, what, target) {
  if (change.do === 'add' && target && (isWithin(change.where) || target.parent)) {
    const made = nameMade(screen, change.new) || newIn(screen, change.new, isWithin(change.where) ? target : target.parent)
    putAt(made, change.where, target)
    return made
  }
  if (change.do === 'remove' && what && what.parent) {
    takeOut(what)
  }
  if (change.do === 'move' && what && target && what.parent && !insidesOf(what).includes(target) && (change.where === 'inside' || target.parent)) {
    takeOut(what)
    putAt(what, change.where, target)
  }
  if (change.do === 'say' && what) {
    what.children = fieldNodes(saidBy(change), what)
  }
  return what
}

const homeOf = (shipped, node) => (node ? node.added || placeOf(shipped, node.madeOf) : null)

function findHome(screen, shipped, home) {
  const wanted = home && !home.added ? nodeAt(shipped, home) : null
  return (home && insidesOf(screen).find((node) => (home.added ? node.added && keyOf(node.added) === keyOf(home) : wanted && node.madeOf === wanted))) || null
}

export function asHomes(shipped, changes) {
  const screen = twinOf(shipped)
  return changes.map((change) => {
    const target = nodeAt(screen, change.at)
    const at = homeOf(shipped, target)
    const what = doIt(screen, change, nodeAt(screen, change.what), target)
    return { ...change, what: homeOf(shipped, what), ...(change.at ? { at } : {}) }
  })
}

export function asWritten(shipped, changes) {
  const screen = twinOf(shipped)
  return changes.map(({ what: home, ...change }) => {
    const what = change.do === 'add' ? null : findHome(screen, shipped, home)
    const target = findHome(screen, shipped, change.at)
    const written = { ...change, ...(change.do === 'add' ? {} : { what: placeOf(screen, what) }), ...(change.at ? { at: placeOf(screen, target) } : {}) }
    doIt(screen, change, what, target)
    return written
  })
}

// The bar over the columns of a board, as an element of it: a client draws the first there is. One without a field takes the app's away.
function putBar(screen, { field, tones, sum }) {
  const at = screen.children.findIndex((child) => child.tag === 'progressbar')
  if (field) {
    const colors = JSON.stringify(tones || {})
    screen.children.unshift({ tag: 'progressbar', attrs: { field, colors, ...(sum ? { sum_field: sum } : {}) }, children: [], parent: screen })
  } else if (at >= 0) {
    screen.children.splice(at, 1)
  }
}

// The elements of the screen these changes, given as homes, make: enough to read its attributes and fields from. What is there only at
// times is not among them: that is read from the changes (whenAt in changes.js).
export function drawnFrom(shipped, changes) {
  const screen = twinOf(shipped)
  for (const change of changes) {
    const what = doIt(screen, change, change.do === 'add' ? null : findHome(screen, shipped, change.what), findHome(screen, shipped, change.at))
    if (change.do === 'set' && what) {
      what.attrs = change.attribute === 'main' ? mainAttrs(what.attrs, change.value === '1') : { ...what.attrs, [change.attribute]: change.value }
    }
    if (change.do === 'bar') {
      putBar(screen, change)
    }
  }
  return screen
}

// The homes of all that stands within an element once these changes, given as homes, are made.
export function homesIn(shipped, changes, home) {
  const holder = findHome(drawnFrom(shipped, changes), shipped, home)
  return holder ? insidesOf(holder).slice(1).map((node) => homeOf(shipped, node)).filter(Boolean) : []
}

// The screen as these changes leave it: where an element with this home is now, and the home of what is at a place.
export function whereabouts(shipped, changes) {
  const screen = twinOf(shipped)
  for (const change of changes) {
    doIt(screen, change, nodeAt(screen, change.what), nodeAt(screen, change.at))
  }
  return {
    placeOf: (home) => placeOf(screen, findHome(screen, shipped, home)),
    homeOf: (place) => homeOf(shipped, nodeAt(screen, place)),
  }
}
