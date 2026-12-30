// Where a step that is dragged would land.
const FAR = 160 // pixels from the pointer: further away nothing opens

// The place nearest to the pointer. `spots`: [{ place, box }], in the order they are read; beside a place counts more than above or
// below it, so that of two ways next to each other the one under the pointer is meant. Null where none is near.
export function nearestSpot(spots, { clientX, clientY }) {
  const outside = (at, from, to) => Math.max(from - at, 0, at - to)
  const far = ({ box }) => (outside(clientX, box.left, box.right) * 2) + outside(clientY, box.top, box.bottom)
  const [first] = spots.map((spot) => ({ spot, away: far(spot) })).sort((one, other) => one.away - other.away)
  return first && first.away <= FAR ? first.spot.place : null
}
