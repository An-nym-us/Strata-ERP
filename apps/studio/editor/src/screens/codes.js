// Barcodes and QR codes on a printed document: what can be one, and a picture of one for the sheet. The picture only looks like it: the
// printed file has the code that can be scanned (src/documents).
import { codeOf } from './places.js'

const MOST_LETTERS = 80 // of a barcode, 600 bytes in a QR code
const MOST_BYTES = 600

// A text or a whole number.
export const canBeCode = (field) => ['char', 'text', 'integer'].includes(field.type)

// How a field is drawn for its text: { kind: 'barcode', 'qrcode' or '', why: why it is printed as words all the same }, '' for no such
// reason. `place`: what it stands in, 'document', 'title', 'group', 'list', or 'p' for a sentence.
export function codeFor(node, field, text, place) {
  const wanted = codeOf(node)
  const hasPlace = wanted === 'qrcode' ? place === 'document' : ['document', 'title', 'list'].includes(place)
  if (!wanted || !hasPlace || !field || !canBeCode(field)) {
    return { kind: '', why: '' }
  }
  const why = wanted === 'qrcode' ? (new TextEncoder().encode(text).length > MOST_BYTES ? 'long' : '') : /[^ -~]/u.test(text) ? 'letters' : text.length > MOST_LETTERS ? 'long' : ''
  return { kind: why ? '' : wanted, why }
}

// Numbers that look thrown together and are always the same for a text.
function scattered(text) {
  let state = 7
  for (const letter of text) {
    state = ((state * 31) + letter.codePointAt(0)) % 65521
  }
  return () => {
    state = ((state * 251) + 11) % 65521
    return state
  }
}

const rect = (x, y, wide, high) => `M${x} ${y}h${wide}v${high}h-${wide}z`

// Bars for a text, as { path, wide, high } to draw: six strokes for each letter, between the strokes every barcode begins and ends with.
export function barsFor(text) {
  const next = scattered(text)
  const strokes = [2, 1, 1, 2, ...Array.from({ length: Math.min(text.length, MOST_LETTERS) * 6 }, () => 1 + (next() % 3)), 2, 3, 2, 1, 2]
  const parts = []
  let x = 0
  strokes.forEach((wide, nth) => {
    if (nth % 2 === 0) {
      parts.push(rect(x, 0, wide, 40))
    }
    x += wide
  })
  return { path: parts.join(''), wide: x, high: 40 }
}

const SIDE = 25 // squares beside each other
const MARK = 7 // of them each of the three marks in the corners
// The same as the squares of a QR code.
export function squaresFor(text) {
  const next = scattered(text)
  const far = SIDE - MARK
  const isCorner = (x, y) => (x <= MARK && y <= MARK) || (x >= far - 1 && y <= MARK) || (x <= MARK && y >= far - 1)
  const marks = [[0, 0], [far, 0], [0, far]].map(([x, y]) => `${rect(x, y, MARK, 1)}${rect(x, y + MARK - 1, MARK, 1)}${rect(x, y + 1, 1, MARK - 2)}${rect(x + MARK - 1, y + 1, 1, MARK - 2)}${rect(x + 2, y + 2, 3, 3)}`)
  const squares = Array.from({ length: SIDE * SIDE }, (_, at) => [at % SIDE, Math.floor(at / SIDE)]).filter(([x, y]) => !isCorner(x, y) && next() % 2 === 0)
  return { path: [...marks, ...squares.map(([x, y]) => rect(x, y, 1, 1))].join(''), wide: SIDE, high: SIDE }
}
