// Where the elements of a screen are while changes are made to it. An element without a name is known by its number among those
// of its kind, and every move changes the numbers. So the editor knows each by its home, which never changes: its place on the
// screen as the apps ship it, or for one that was added its name and `added`. The server takes places as the changes before
// each left them: `asWritten` makes those of homes, `asHomes` homes of those.
import { keyOf, nodeAt, placeOf } from './places.js'

// A copy to move about in; each element remembers the one it was made of.
function twinOf(node, parent = null) {
  const twin = { ...node, parent, madeOf: node }
  twin.children = (node.children || []).map((child) => (child.tag ? twinOf(child, twin) : child))
  return twin
}
const insidesOf = (node) => [node, ...(node.children || []).filter((child) => child.tag).flatMap(insidesOf)]

function putAt(node, where, target) {
  const holder = where === 'inside' ? target : target.parent
  const at = where === 'inside' ? holder.children.length : holder.children.indexOf(target) + (where === 'after' ? 1 : 0)
  holder.children.splice(at, 0, node)
  node.parent = holder
}

// Does a change as the server does (Changes.h); it gives the element it is about. What cannot be done the server refuses, so
// here it is left as it was.
function doIt(screen, change, what, target) {
  if (change.do === 'add' && target && (change.where === 'inside' || target.parent)) {
    const nth = insidesOf(screen).filter((node) => node.added && node.tag === change.new.tag && node.attrs.name === change.new.name).length + 1
    const made = { tag: change.new.tag, attrs: { name: change.new.name }, children: [], added: { tag: change.new.tag, name: change.new.name, nth, added: true } }
    putAt(made, change.where, target)
    return made
  }
  if (change.do === 'remove' && what && what.parent) {
    what.parent.children.splice(what.parent.children.indexOf(what), 1)
  }
  if (change.do === 'move' && what && target && what.parent && !insidesOf(what).includes(target) && (change.where === 'inside' || target.parent)) {
    what.parent.children.splice(what.parent.children.indexOf(what), 1)
    putAt(what, change.where, target)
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

// The elements of the screen these changes, given as homes, make: enough to read its attributes and fields from.
export function drawnFrom(shipped, changes) {
  const screen = twinOf(shipped)
  for (const change of changes) {
    const what = doIt(screen, change, change.do === 'add' ? null : findHome(screen, shipped, change.what), findHome(screen, shipped, change.at))
    if (change.do === 'set' && what) {
      what.attrs = { ...what.attrs, [change.attribute]: change.value }
    }
  }
  return screen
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
