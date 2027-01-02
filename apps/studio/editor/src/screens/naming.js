// What can be called otherwise and what can be hidden on a screen, wherever that is asked: by the panel, by the bar at the thing or by
// a key. What an app decides after Studio cannot: a change of it would not be seen.
import { notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { withAttribute } from './changes.js'
import { nodeAt } from './places.js'

const CALLED = ['field', 'group', 'page', 'button', 'separator', 'filter']
const HIDDEN = ['field', 'group', 'page', 'button', 'separator', 'notebook']

// Whether no later view decides `thing` of the element with this home. Where one changed what is in a table, its columns are all
// decided there.
export function isOpen(screen, home, thing) {
  const later = screen.decidedAt(home)
  return !later.has(thing) && !later.has('gone') && !(home?.lines && later.has('inside'))
}

// A line between the filters of a search has no words, and one of an app stays: it can be moved to the end, where it parts nothing.
const isLineOf = (screen, node) => screen.kind === 'search' && node.tag === 'separator'
const isToStay = (screen, node) => node.tag === 'search' || (isLineOf(screen, node) && !screen.homeOf(node)?.added)
// On a card a field stands without a label, and a button has words.
const isCallable = (screen, node) => CALLED.includes(node.tag) && !isLineOf(screen, node) && (screen.kind === 'kanban' ? node.tag === 'button' : screen.kind !== 'document')
export const isHidable = (screen, node) => (screen.kind === 'search' ? !isToStay(screen, node) : screen.kind !== 'document' && HIDDEN.includes(node.tag))
export const mayBeCalled = (screen, node) => isCallable(screen, node) && isOpen(screen, screen.homeOf(node), 'string')
export const mayBeHidden = (screen, node) => isHidable(screen, node) && isOpen(screen, screen.homeOf(node), 'invisible')

// How the apps ship an attribute of an element, '' where they say nothing.
export const shippedOf = (screen, home, attribute) => (!home.added && nodeAt(screen.shipped, home)?.attrs[attribute]) || ''

const sayWhy = (screen, home) => screen.decidedLines(home).forEach((line) => notify(t('{0} decides this after Studio: {1}. A change of it here would not be seen.', line.app, line.words)))

// Begins to type another name for what is picked, where it stands. True where the key was for that.
export function rename(screen) {
  const node = screen.pickedNode()
  if (!node || !isCallable(screen, node)) {
    return false
  }
  if (mayBeCalled(screen, node)) {
    screen.typing = screen.picked
  } else {
    sayWhy(screen, screen.picked)
  }
  return true
}

// Hides what is picked: what Studio added goes off whole, and what is on a search is taken off it. True where that was for a thing
// that can be hidden.
export function hide(screen) {
  const node = screen.pickedNode()
  if (!node || !isHidable(screen, node)) {
    return false
  }
  const { picked } = screen
  if (!mayBeHidden(screen, node)) {
    sayWhy(screen, picked)
  } else if (picked.added || screen.kind === 'search') {
    screen.takeOff()
  } else {
    screen.takeAway((changes) => withAttribute(changes, picked, 'invisible', '1', shippedOf(screen, picked, 'invisible')), 'invisible')
  }
  return true
}
