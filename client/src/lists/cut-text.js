// A line of a table is one row high, so that many are followed at once: a text too long for its cell is cut off there, and
// said whole beside it while one points at it (WholeText.vue). Here: which cells are cut, how wide a column is, and what of a
// cell is out of sight.
import { isNumber } from '../shared/format.js'

const CUT = new Set(['char', 'text', 'html', 'many2one', 'many2many', 'one2many', 'reference'])
const MOST = 2000 // letters of a text told beside its cell; its record's own form says all of it
const PARTS = '.one-line, .f-read, .tags' // what stands in a cell and is cut off by it

// The widths a column's view keeps it to (min_width="60" max_width="200"), in pixels; 0 where it says none.
export function widthLimits(attrs) {
  const [least, most] = [attrs.min_width, attrs.max_width].map((said) => Number.parseInt(said, 10) || 0)
  return { least, most }
}

// A width as those limits allow it.
export const withinLimits = (width, { least, most }) => Math.max(least, Math.min(width, most || width))

// How a field's cell looks: a number, a date or a choice is never cut, as half of one would be another, unless its view
// (`attrs`) keeps the column to a greatest width: it ends in dots then, and is said whole beside its cell.
export function cellLook(field, attrs = {}) {
  const cut = (CUT.has(field.type) && !field.file) || widthLimits(attrs).most > 0
  return { num: isNumber(field), cut, whole: !cut }
}

// How wide the cells of a column are whose view says so (width="120", min_width="60", max_width="200"), as styles. What is cut
// is cut off there, and said whole beside its cell as ever; anything else takes more room than its width where it needs it.
export function widthOf({ width, field, node }) {
  const limits = widthLimits(node.attrs)
  const usual = width && withinLimits(width, limits)
  const least = limits.least || usual
  const most = limits.most || (cellLook(field).cut ? usual : 0)
  // A browser shares what a table has left over among the columns without a width, whatever their greatest is: one that has only
  // a greatest is drawn as wide as that, and narrower where there is no room.
  const sizes = Object.entries({ width: usual || limits.most, minWidth: least, maxWidth: most }).filter(([, size]) => size)
  return sizes.length ? Object.fromEntries(sizes.map(([name, size]) => [name, `${size}px`])) : null
}

// Whether a column's heading takes more lines and not more room.
export const isNarrow = ({ width, node }) => width > 0 || widthLimits(node.attrs).most > 0

// A table fills its frame. Where that would stretch a column over its greatest width, as no column is there to take what is
// left over, it is as wide as its columns.
export const tableWidth = (columns) => (columns.every(isNarrow) && columns.some(({ node }) => widthLimits(node.attrs).most) ? { width: 'auto' } : null)

const isCut = (element) => element.scrollWidth > element.clientWidth + 1 || element.scrollHeight > element.clientHeight + 1

function wordsOf(cell) {
  const tags = [...cell.querySelectorAll('.tag')]
  return tags.length ? tags.map((tag) => tag.firstChild.textContent).join(', ') : cell.innerText.trim()
}

// The cell of a table that `target` stands in and the text it does not show whole; null where all of it is seen, or where it is typed in.
export function cutTextAt(target) {
  const cell = target?.closest?.('.grid tbody td')
  if (!cell) {
    return null
  }
  const box = cell.querySelector('textarea, input[type="text"]')
  if (box && box === box.ownerDocument.activeElement) {
    return null
  }
  const cut = box ? isCut(box) : [cell, ...cell.querySelectorAll(PARTS)].some(isCut)
  const text = cut ? (box && box.value) || wordsOf(cell) : ''
  return text ? { cell, text: text.length > MOST ? `${text.slice(0, MOST)}…` : text } : null
}
