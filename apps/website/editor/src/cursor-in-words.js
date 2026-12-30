// Where the cursor stands in a box of words (WordsOnPage.vue), and putting it there.
import { placeAt, plain, readRuns } from './runs.js'

const CURSOR = '\u0001' // nobody types it: it keeps the place while words are read, or an empty last row would not be told

// The words between one end of the box and the cursor. Where the cursor is in a row of its own, the browser has made an element for it.
function wordsUpTo(box, { container, offset, isBefore }) {
  const range = document.createRange()
  range.selectNodeContents(box)
  range[isBefore ? 'setEnd' : 'setStart'](container, offset)
  const copy = document.createElement('div')
  copy.append(range.cloneContents())
  let holder = copy
  for (let around = container.nodeType === Node.TEXT_NODE ? container.parentNode : container; around !== box; around = around.parentNode) {
    holder = isBefore ? holder.lastElementChild : holder.firstElementChild
  }
  holder[isBefore ? 'append' : 'prepend'](CURSOR)
  return plain(readRuns(copy)).replace(CURSOR, '')
}

// { before, after, isChosen }: the words before the cursor and those behind it, without those that are chosen.
export function wordsAround(box) {
  const selection = getSelection()
  const range = selection.rangeCount ? selection.getRangeAt(0) : null
  if (!range || !box.contains(range.commonAncestorContainer)) {
    return { before: plain(readRuns(box)), after: '', isChosen: false }
  }
  return {
    before: wordsUpTo(box, { container: range.startContainer, offset: range.startOffset, isBefore: true }),
    after: wordsUpTo(box, { container: range.endContainer, offset: range.endOffset, isBefore: false }),
    isChosen: !range.collapsed,
  }
}

// The place under a spot of the window, as [node, offset], null where that is not in the box.
export function placeUnder(box, { x, y }) {
  const position = document.caretPositionFromPoint?.(x, y)
  const range = position ? null : document.caretRangeFromPoint?.(x, y)
  const [node, offset] = position ? [position.offsetNode, position.offset] : [range?.startContainer, range?.startOffset]
  return node && box.contains(node) ? [node, offset] : null
}

// Puts the cursor into the box: `caret` is 'all' for all words chosen, 'start', 'end', a number of letters, or { x, y } in the window.
export function putCursor(box, caret) {
  box.focus({ preventScroll: true })
  const selection = getSelection()
  selection.selectAllChildren(box)
  const place = typeof caret === 'number' ? placeAt(box, caret) : caret.x === undefined ? null : placeUnder(box, caret)
  if (place) {
    selection.collapse(...place)
  } else if (caret === 'start') {
    selection.collapseToStart()
  } else if (caret !== 'all') {
    selection.collapseToEnd()
  }
}
