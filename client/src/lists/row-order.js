// The order a person gives rows by dragging them: a list whose first column is a grip (widget="handle", as Odoo writes it)
// keeps it in a number of each record. What stands in that column is for the grip (RowGrip.vue) and never shown.
const isGrip = (column) => column.widget === 'handle'
export const gripIn = (columns) => columns.find(isGrip) || null
export const withoutGrip = (columns) => columns.filter((column) => !isGrip(column))

// The numbers of rows that now stand in this order: the same ones, the lowest first, and each above the one before it.
export function numbersInOrder(numbers) {
  const out = []
  for (const number of [...numbers].sort((one, other) => one - other)) {
    out.push(out.length ? Math.max(number, out.at(-1) + 1) : number)
  }
  return out
}

// The list with the one at `from` standing at `to`.
export function movedTo(list, from, to) {
  const rest = list.filter((_one, at) => at !== from)
  return [...rest.slice(0, to), list[from], ...rest.slice(to)]
}

// How many places the row at `own` goes, down or up (negative), for a pointer at the height `y`; `boxes`: where the rows
// stand. It changes places with another only once it lies wholly past it: a low row on a high one would else swing to and fro.
export function placesTo(boxes, own, y) {
  const { height } = boxes[own]
  let steps = 0
  while (own + steps + 1 < boxes.length && y > boxes[own + steps + 1].bottom - height) {
    steps += 1
  }
  while (steps <= 0 && own + steps > 0 && y < boxes[own + steps - 1].top + height) {
    steps -= 1
  }
  return steps
}
