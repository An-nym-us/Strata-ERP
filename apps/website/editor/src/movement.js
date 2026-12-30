// How a section and its pieces come into view, for showing it once on the canvas (PageCanvas.vue). A visitor's page has these
// classes from the server (RenderFrame.cpp); the one that is drawn for the editor has none and stands still. When a piece that
// comes in its turn begins, a visitor's page counts among those that are seen together (Script.cpp): here all of them are.
const LONGEST_DELAY = 20 // tenths of a second
const APART = 2 // tenths of a second between one piece and the next

const classesOf = ({ appear, appear_by = 'usual' }, after = 0) => [`appear-${appear}`, ...(appear_by === 'usual' ? [] : [`moves-${appear_by}`]), ...(after ? [`after-${after}`] : [])]

// Whether the pieces of a section come one after the other.
export const isInTurn = (section) => Boolean(section.in_turn && section.appear && !section.window)

// What moves: the section as a whole, for which `item` is '', or its pieces; only this `item` where one is given. `order`:
// the pieces as they are read.
export function movementsOf(section, item, order) {
  const inTurn = isInTurn(section)
  const ofPiece = (piece) => (piece.appear ? classesOf(piece, piece.appear_after) : inTurn ? classesOf(section, Math.min(APART * Math.max(0, order.indexOf(piece.id)), LONGEST_DELAY)) : [])
  const pieces = (item ? [item] : section.items).map((piece) => ({ item: piece.id, classes: ofPiece(piece) })).filter(({ classes }) => classes.length)
  const isWhole = !item && section.appear && !inTurn && !section.window
  return isWhole ? [{ item: '', classes: classesOf(section) }, ...pieces] : pieces
}
