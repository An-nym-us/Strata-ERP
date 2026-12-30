// How the client moves, in one place: which way a screen comes in, how far apart the items of
// a list start, and how a number counts from one value to the next. The movements themselves
// are in style.css ("motion"); a screen gets them by using its classes, with nothing of its own.

import { depthOfTrail, trailOf } from './trail.js'

// Whether the person asked their system for less motion: then nothing slides or counts.
export function reducedMotion() {
  return typeof matchMedia === 'function' && matchMedia('(prefers-reduced-motion: reduce)').matches
}

// How deep a screen is: the home grid 0, an action's list, the person's account or preferences and the Apps screen 1, one
// record 2, and each record reached from it through a link one more.
export function depthOf(route) {
  const trail = trailOf(route)
  if (!trail) {
    return route && ['account', 'apps', 'preferences'].includes(route.name) ? 1 : 0
  }
  return depthOfTrail(trail)
}

// The way the next screen comes in: from the right when going deeper, from the left when
// coming back, and in place between screens of the same depth.
export function slideOf(from, to) {
  const before = depthOf(from)
  const after = depthOf(to)
  return after > before ? 'forward' : after < before ? 'back' : 'same'
}

// How long after the first item the item at `index` starts, in milliseconds. Capped, so that
// a long list is all there in a third of a second.
export function staggerOf(index, step = 28, most = 12) {
  return Math.min(Math.max(index, 0), most) * step
}

// What a count shows at `part` (0 to 1) of its way from one number to another: quick at
// first, settling at the end. `digits` is how many decimals the number is shown with, so that
// a count of whole things never shows a fraction.
export function countAt(from, to, part, digits = 0) {
  if (part >= 1) {
    return to
  }
  const eased = 1 - ((1 - Math.max(part, 0)) ** 3)
  const scale = 10 ** digits
  return Math.round((from + ((to - from) * eased)) * scale) / scale
}

// The number last drawn in a place (a record's field, a list's total), so that the same place
// drawn anew counts on from it and not from zero. Only the latest few hundred are kept.
const drawnBefore = new Map()
const KEPT = 300

export function recall(place) {
  return place && drawnBefore.has(place) ? drawnBefore.get(place) : 0
}

export function remember(place, number) {
  if (!place) {
    return
  }
  drawnBefore.delete(place) // so that the newest is the last to go
  drawnBefore.set(place, number)
  if (drawnBefore.size > KEPT) {
    drawnBefore.delete(drawnBefore.keys().next().value)
  }
}
