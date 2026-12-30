// What tests ask of sections that are ready to be put on a page, whoever put them together (ready.js, first-site.js).
const cellsOf = ({ col, row, span, rows }) => Array.from({ length: span * rows }, (_, at) => `${col + (at % span)}/${row + Math.floor(at / span)}`)

// Whether each of these pieces has a place of its own on the twelve columns: none lies on another or beside the page.
export function standApart(items) {
  const cells = items.flatMap(cellsOf)
  return new Set(cells).size === cells.length && items.every(({ col, span, row, rows }) => col >= 1 && col + span <= 13 && row >= 1 && rows >= 1)
}
