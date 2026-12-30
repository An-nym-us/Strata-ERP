// The changes a person makes to a screen: a list the server turns into a view (Changes.h). In the editor every change names its
// elements by their homes (homes.js), so that two about the same element are found, whatever was moved between them.
import { keyOf, samePlace } from './places.js'
import { written } from '../kit/written.js'
import { t } from '@client/shared/texts.js'

export const isAbout = (change, home) => samePlace(change.what, home)

// Roles are said last: whatever leaves an element after it was kept to a role stays kept to it on the server, and the panel
// would not say so.
const isRoles = (one) => one.do === 'roles'
// review: that an element keeps its roles however it is moved, renamed, taken off, put back or undone
const rolesLast = (changes) => [...changes.filter((one) => !isRoles(one)), ...changes.filter(isRoles)]

export const moved = (changes, what, where, at) => rolesLast([...changes, { do: 'move', what, where, at }])

// Sets something of an element. What was set before by the same person gives way; `shipped`: the value stands as the app
// ships it again, so nothing is left to say.
function put(changes, change, sameThing, shipped) {
  const rest = changes.filter((one) => !(sameThing(one) && isAbout(one, change.what)))
  return shipped ? rest : rolesLast([...rest, change])
}
export const withAttribute = (changes, what, attribute, value, shipped) => put(changes, { do: 'set', what, attribute, value }, (one) => one.do === 'set' && one.attribute === attribute, value === shipped)
export const rolesAt = (changes, what) => changes.find((one) => isRoles(one) && isAbout(one, what))?.roles || []
// Puts these roles in the place of those `rolesAt` gives. What an app took along may leave more lists of them on an element, each
// asked beside the others: those stay, and are shown one after the other as the one before is taken away.
export function withRoles(changes, what, roles) {
  const shown = written(rolesAt(changes, what))
  const isShown = (one) => isRoles(one) && isAbout(one, what) && written(one.roles) === shown
  const place = changes.findIndex(isShown)
  const said = roles.length ? [{ do: 'roles', what, roles }] : []
  return rolesLast(place < 0 ? [...changes, ...said] : [...changes.slice(0, place), ...said, ...changes.slice(place).filter((one) => !isShown(one))])
}

// A new element: { tag, name }; `more`: what is set of it at once. An added field, a tab or a heading is one change to undo.
export function added(changes, element, where, at, more = {}) {
  const nth = changes.filter((one) => one.do === 'add' && one.new.tag === element.tag && one.new.name === element.name).length + 1
  const what = { tag: element.tag, name: element.name, nth, added: true }
  return rolesLast([...changes, { do: 'add', what, new: element, where, at }, ...Object.entries(more).map(([attribute, value]) => ({ do: 'set', what, attribute, value }))])
}

// Undoes all that was done to an element. One that was added goes: what was added into it goes along, what was moved into it
// is where it was before, and what stands beside it stays there.
export function putBack(changes, home) {
  const gone = new Map() // what was added and goes -> where it stood
  return changes.flatMap((one) => {
    const lost = one.at && gone.get(keyOf(one.at))
    const now = lost ? { ...one, where: lost.where, at: lost.at } : one
    if (one.do === 'add' && (isAbout(one, home) || (lost && one.where === 'inside'))) {
      gone.set(keyOf(one.what), now)
      return []
    }
    const isIdle = isAbout(one, home) || gone.has(keyOf(one.what)) || (lost && (one.where === 'inside' || samePlace(now.at, now.what)))
    return isIdle ? [] : [now]
  })
}
export const hiddenBy = (changes) => changes.filter((one) => one.do === 'remove' || (one.do === 'set' && one.attribute === 'invisible' && one.value === '1')).map((one) => one.what)
// What is taken off is for nobody: its roles would be said of an element that is not there.
export const without = (changes, what) => rolesLast([...changes.filter((one) => !isRoles(one) || !isAbout(one, what)), { do: 'remove', what }])
// Says something else of a new element, where it is made: what a filter of Studio's own groups by.
export const remade = (changes, what, more) => changes.map((one) => (one.do === 'add' && isAbout(one, what) ? { ...one, new: { ...one.new, ...more } } : one))

// What `changes` do that the `published` ones do not, and what of those was put back, as sentences. `call`: what an element is
// called, by its home; `roleName`: a role by its key.
export function sentences(changes, published, call, roleName) {
  const said = {
    add: (one) => t('{0} added', call(one.what)),
    remove: (one) => t('{0} taken off', call(one.what)),
    move: (one) => t('{0} moved', call(one.what)),
    roles: (one) => t('{0} only for {1}', call(one.what), one.roles.map(roleName).join(', ')),
    set: (one) => {
      const switched = { invisible: [t('{0} hidden'), t('{0} always shown')], required: [t('{0} has to be filled in'), t('{0} may be left empty')], readonly: [t('{0} cannot be typed in'), t('{0} can be typed in')] }[one.attribute]
      return switched ? switched[one.value === '1' ? 0 : 1].replace('{0}', call(one.what)) : one.attribute === 'string' ? t('{0} is called "{1}"', call(one.what), one.value) : t('{0}: words changed', call(one.what))
    },
  }
  // All that was done to one thing of one element, together: several moves are one.
  const byThing = (list) => {
    const things = new Map()
    for (const one of list.filter((change) => change.what)) {
      const key = `${one.do} ${one.attribute || ''} ${keyOf(one.what)}`
      things.set(key, [...(things.get(key) || []), one])
    }
    return things
  }
  const [now, before] = [byThing(changes), byThing(published)]
  // Of what is new only that it was added: not what it is called, which stands there, nor where it was taken since.
  const isSaid = (one) => one.what.added && (one.do === 'move' || one.attribute === 'string') && !published.some((other) => other.do === 'add' && isAbout(other, one.what))
  const sameIn = (key) => before.has(key) && written(before.get(key)) === written(now.get(key))
  // Not of what is hidden from everybody, nor of what was added and is gone.
  const isShown = (home) => !hiddenBy(changes).some((other) => samePlace(other, home)) && (!home.added || changes.some((one) => one.do === 'add' && isAbout(one, home)))
  const noLonger = (one) => (isRoles(one) && isShown(one.what) ? t('{0} is there for everybody again', call(one.what)) : t('{0} put back as the app has it', call(one.what)))
  return [
    ...[...now].filter(([key, [first]]) => !sameIn(key) && !isSaid(first)).flatMap(([, list]) => (isRoles(list[0]) ? list : list.slice(-1)).map((one) => said[one.do](one))),
    ...new Set([...before].filter(([key]) => !now.has(key)).map(([, [one]]) => noLonger(one))),
  ]
}
