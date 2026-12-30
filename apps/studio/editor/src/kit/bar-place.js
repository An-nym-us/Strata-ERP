// Where the small bar beside what is picked stands (ThingBar.vue): over it, and where there is no room for that under it or in it.
const APART = 8 // pixels between the bar and the edge it stands at

// `box` { left, top, width, height } is what is picked, `size` { width, height } the bar, `page` { width, height, top, bottom } the page,
// the last two what of it is in sight. All are pixels from the page's upper left corner, and so is what it gives: { left, top, where },
// `where` being 'above', 'below' or 'inside'. The bar begins where the box begins: at its right side where the page is read `fromRight`.
export function barPlace(box, size, page, fromRight) {
  const [roomBeside, roomBelow] = [page.width - size.width, page.height - size.height]
  const beginning = fromRight ? box.left + box.width - size.width : box.left
  const least = fromRight ? Math.min(0, roomBeside) : 0 // on a page narrower than the bar its beginning stays in sight
  const left = Math.max(least, Math.min(beginning, roomBeside))
  const placed = (top, where) => ({ left, top: Math.max(0, Math.min(top, roomBelow)), where })
  const above = box.top - APART - size.height
  const below = box.top + box.height + APART
  if (above >= page.top) {
    return placed(above, 'above')
  }
  return below + size.height <= page.bottom ? placed(below, 'below') : placed(Math.max(box.top, page.top) + APART, 'inside')
}
