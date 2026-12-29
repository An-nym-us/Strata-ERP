// Where the debug card of a field goes: beside the label or column header it belongs to, never over
// it, and inside the window where there is room. The card is measured before it is placed.

const GAP = 8 // space between the trigger and the card
const EDGE = 8 // space the card keeps from the window's edges

// `trigger`: the label's or header's rectangle; `card`: how wide and tall the card wants to be;
// `windowSize`: the visible width and height. `maxHeight` is given only when neither above nor
// below holds the whole card: the card then scrolls in the room its chosen side has.
export function placeFieldCard(trigger, card, windowSize) {
  const between = (value, low, high) => Math.max(low, Math.min(value, high))
  const left = between(trigger.left, EDGE, Math.max(EDGE, windowSize.width - card.width - EDGE))
  const below = windowSize.height - EDGE - (trigger.bottom + GAP)
  const above = trigger.top - GAP - EDGE
  if (below >= card.height) {
    return { left, top: trigger.bottom + GAP }
  }
  if (above >= card.height) {
    return { left, top: trigger.top - GAP - card.height }
  }
  const right = windowSize.width - EDGE - (trigger.right + GAP)
  const top = between(trigger.top, EDGE, Math.max(EDGE, windowSize.height - card.height - EDGE))
  if (right >= card.width) {
    return { left: trigger.right + GAP, top }
  }
  if (trigger.left - GAP - card.width >= EDGE) {
    return { left: trigger.left - GAP - card.width, top }
  }
  if (below >= above) {
    return { left, top: trigger.bottom + GAP, maxHeight: Math.max(0, below) }
  }
  return { left, top: trigger.top - GAP - Math.min(card.height, above), maxHeight: Math.max(0, above) }
}

// Such a place as a style: a browser takes no bare number for a length.
export const styleOfPlace = (place) => Object.fromEntries(Object.entries(place).map(([name, length]) => [name, `${length}px`]))
