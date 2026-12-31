// Where the small bar beside what is picked stands (ThingBar.vue): over it, and where there is no room for that under it or in it. Where
// it would cover something else one could press, it stands at the nearest place where it does not.
const APART = 8 // pixels between the bar and the edge it stands at
const FAR = 120 // pixels between them from which on it would look like the bar of something else

// How much of the `others` a bar of this size covers at a place, in square pixels.
const coveredAt = ({ left, top }, size, others) =>
  others.reduce((sum, one) => {
    const wide = Math.min(left + size.width, one.right) - Math.max(left, one.left)
    const high = Math.min(top + size.height, one.bottom) - Math.max(top, one.top)
    return sum + (Math.max(0, wide) * Math.max(0, high))
  }, 0)

// How far a bar of this size stands from the box, 0 where it lies on it.
function gapTo(box, { left, top }, size) {
  const beside = Math.max(0, box.left - left - size.width, left - box.left - box.width)
  return Math.hypot(beside, Math.max(0, box.top - top - size.height, top - box.top - box.height))
}

// `box` { left, top, width, height } is what is picked, `size` { width, height } the bar, `page` { width, height, top, bottom, left, right }
// the page, the last four what of it is in sight, all of its width where the last two are left out. All are pixels from the page's upper
// left corner, and so is what it gives: { left, top, where }, `where` being 'above', 'below', 'inside' or 'beside'. The bar begins where
// the box begins: at its right side where the page is read `fromRight`. `others` { left, top, right, bottom }: what else can be pressed.
// Where nothing near is free the bar covers as little of them as it can. With a box that is out of sight the bar is so too.
export function barPlace(box, size, page, fromRight, others = []) {
  const [roomBeside, roomBelow] = [page.width - size.width, page.height - size.height]
  const sides = [box.left, box.left + box.width - size.width]
  const [beginning, end] = fromRight ? [sides[1], sides[0]] : sides
  const least = fromRight ? Math.min(0, roomBeside) : 0 // on a page narrower than the bar its beginning stays in sight
  const placed = (top, where, from = beginning) => ({ left: Math.max(least, Math.min(from, roomBeside)), top: Math.max(0, Math.min(top, roomBelow)), where })
  const [above, below, inside] = [box.top - APART - size.height, box.top + box.height + APART, Math.max(box.top, page.top) + APART]
  const usual = above >= page.top ? placed(above, 'above') : below + size.height <= page.bottom ? placed(below, 'below') : placed(inside, 'inside')
  const covers = (place) => coveredAt(place, size, others)
  const isBoxSeen = box.top < page.bottom && box.top + box.height > page.top
  if (!covers(usual) || !isBoxSeen) {
    return usual
  }
  const middle = box.top + ((box.height - size.height) / 2)
  // In the thing itself its end comes first: at its beginning is its name.
  const near = [placed(below, 'below'), placed(above, 'above', end), placed(below, 'below', end), placed(middle, 'inside', end), placed(inside, 'inside', end), placed(middle, 'inside'), placed(inside, 'inside')]
  const inRow = others.flatMap((one) => [one.right, one.left - size.width]).map((left) => placed(middle, 'beside', left))
  const inColumn = others.flatMap((one) => [one.top - size.height, one.bottom]).flatMap((top) => sides.map((left) => placed(top, 'beside', left)))
  const farOf = (place) => Math.hypot(place.left - beginning, place.top - middle)
  const { left: seenFrom = 0, right: seenTo = page.width } = page
  const isInSight = ({ left, top }) => top >= page.top && top + size.height <= page.bottom && left >= seenFrom && left + size.width <= seenTo
  const beside = [...inRow, ...inColumn].filter((place) => gapTo(box, place, size) < FAR).sort((one, other) => farOf(one) - farOf(other))
  const places = [usual, ...[...near, ...beside].filter(isInSight)]
  return places.find((place) => !covers(place)) || places.reduce((best, place) => (covers(place) < covers(best) ? place : best))
}
