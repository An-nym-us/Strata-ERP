// Where a small card that belongs to a pressed place goes: beside the pointer, and wholly inside the window.
const EDGE = 12 // how far from the window's edges it stays, in pixels

export function besidePointer(card, { x, y }) {
  const [wide, tall] = [card.offsetWidth, card.offsetHeight]
  const left = x + wide + (EDGE * 2) > innerWidth ? x - wide - EDGE : x + EDGE
  return { left: `${Math.max(EDGE, left)}px`, top: `${Math.max(EDGE, Math.min(y - 20, innerHeight - tall - EDGE))}px` }
}
