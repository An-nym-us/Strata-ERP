// A line of a table is one row high, so that many are followed at once: a text too long for its cell is cut off there, and
// said whole beside it while one points at it (WholeText.vue). Here: which cells are cut, and what of one is out of sight.
import { isNumber } from '../shared/format.js'

const CUT = new Set(['char', 'text', 'html', 'many2one', 'many2many', 'one2many', 'reference'])
const MOST = 2000 // letters of a text told beside its cell; its record's own form says all of it
const PARTS = '.one-line, .f-read, .tags' // what stands in a cell and is cut off by it

// How a field's cell looks: a number, a date or a choice is never cut, as half of one would be another.
export function cellLook(field) {
  const cut = CUT.has(field.type) && !field.file
  return { num: isNumber(field), cut, whole: !cut }
}

// How wide the cells of a column are whose view says so (width="120"), as styles. What is cut is cut off there, and said whole
// beside its cell as ever; a number, a date or a choice takes more room where it needs it.
export function widthOf({ width, field }) {
  const size = `${width}px`
  return width ? { width: size, minWidth: size, ...(cellLook(field).cut ? { maxWidth: size } : {}) } : null
}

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
