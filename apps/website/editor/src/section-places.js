// Where a section can go on a page: the gaps between those there are, and which of them the pointer is at. Only sums: what is drawn of
// them is SectionGaps.vue, and what is changed by them section-changes.js.
const HALF_A_LINE = 2 // pixels: the line that shows the place is twice as high

const idIn = (sections, at) => sections[at]?.id || ''
// The place `at` so many sections from above, among these: { inFooter, at, after, before }. `after` and `before` are the ids of the
// sections it is between, '' where there is none: the page is drawn a moment after a change, so in the draft the place is found by them.
export const placeIn = (sections, inFooter, at) => ({ inFooter, at, after: idIn(sections, at - 1), before: idIn(sections, at) })

// How many of these sections stand above that place by now: it is beside one of the two it was between, and only where both are gone it
// goes by its number, `at`. `after` and `before` may be left out.
export function placeAmong(sections, { at, after = '', before = '' }) {
  const [above, below] = [after, before].map((id) => sections.findIndex((one) => one.id === id))
  return above >= 0 ? above + 1 : below >= 0 ? below : Math.min(at, sections.length)
}

const gapsAround = (sections, inFooter, start) => [start, ...sections.map(({ box }) => box.bottom)].map((y, at) => ({ ...placeIn(sections, inFooter, at), y }))
const topOf = ([first], otherwise) => (first ? first.box.top : otherwise)
const homesOf = (sections, inFooter) => [false, true].map((isFooter) => sections.filter(({ id }) => inFooter(id) === isFooter))

// gapsOf(sections, { inFooter, main, footer }): [{ inFooter, at, after, before, y }], one above each section and one below the last, of the
// page and of the footer. `sections` are those that are seen, [{ id, box }], from above; `inFooter(id)` says which of them are the
// footer's; `main` and `footer` are the boxes of both, for where they have no section yet. Without `footer` one that is empty has no gap.
export function gapsOf(sections, { inFooter, main, footer = null }) {
  const [page, below] = homesOf(sections, inFooter)
  return [...gapsAround(page, false, topOf(page, main.top)), ...(below.length || footer ? gapsAround(below, true, topOf(below, footer?.top)) : [])]
}

// The gap a place is at on the page as it is seen now; undefined where the footer is empty and `around` has no box of it. `around` is
// what gapsOf() is given.
export function gapOf(place, sections, around) {
  const at = placeAmong(homesOf(sections, around.inFooter)[Number(place.inFooter)], place)
  return gapsOf(sections, around).find((gap) => gap.inFooter === place.inFooter && gap.at === at)
}

// Where a section goes that is let go at this height of the page: { inFooter, at, after, before, y, isLine, box }, the last being what
// is marked. That is a line over the whole width, or, where the page has no section, all of `middle`, the box between its header and its
// footer. `whole` is the box of the page.
export function placeAt(y, sections, { whole, middle }, inFooter) {
  const end = topOf(sections.filter(({ id }) => inFooter(id)), whole.bottom)
  const isBelow = y >= end && end < whole.bottom
  const gaps = gapsOf(sections, { inFooter, main: middle }).filter((gap) => gap.inFooter === isBelow)
  const nearest = gaps.reduce((best, gap) => (Math.abs(gap.y - y) < Math.abs(best.y - y) ? gap : best))
  const isLine = gaps.length > 1
  return { ...nearest, isLine, box: isLine ? { ...whole, top: nearest.y - HALF_A_LINE, bottom: nearest.y + HALF_A_LINE } : middle }
}
