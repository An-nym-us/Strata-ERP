// Where what lies over the screen goes: a small card beside the pointer, a list at the box it belongs to; both inside the window.
const EDGE = 12 // how far from the window's edges they stay, in pixels
const GAP = 2 // between a box and its list
const HIGHEST_LIST = 260

export function besidePointer(card, { x, y }) {
  const [wide, tall] = [card.offsetWidth, card.offsetHeight]
  const left = x + wide + (EDGE * 2) > innerWidth ? x - wide - EDGE : x + EDGE
  return { left: `${Math.max(EDGE, left)}px`, top: `${Math.max(EDGE, Math.min(y - 20, innerHeight - tall - EDGE))}px` }
}

// A list `tall` pixels high goes under its box, and above it where it does not fit under it and has more room there.
export function underBox(box, tall) {
  const under = innerHeight - box.bottom - GAP - EDGE
  const above = box.top - GAP - EDGE
  const isAbove = under < Math.min(tall, HIGHEST_LIST) && above > under
  return {
    left: `${box.left}px`,
    width: `${box.width}px`,
    maxHeight: `${Math.min(HIGHEST_LIST, isAbove ? above : under)}px`,
    top: isAbove ? 'auto' : `${box.bottom + GAP}px`,
    bottom: isAbove ? `${innerHeight - box.top + GAP}px` : 'auto',
  }
}
