// The grid of twelve columns the parts of an arrangement stand on, a web page's pieces as a dashboard's tiles: where something
// lands, and how the others make room. The server's half of it is Grid.h.
export const COLUMNS = 12
export const LAST_ROW = 60
export const MOST_ROWS = 30

const covers = (one, other) => one.id !== other.id && one.col < other.col + other.span && other.col < one.col + one.span && one.row < other.row + other.rows && other.row < one.row + one.rows
const within = (value, least, most) => Math.min(Math.max(value, least), most)

// A piece kept on the grid.
export function fitted(item) {
  const span = within(item.span, 1, COLUMNS)
  const rows = within(item.rows, 1, MOST_ROWS)
  return { ...item, span, rows, col: within(item.col, 1, COLUMNS + 1 - span), row: within(item.row, 1, LAST_ROW + 1 - rows) }
}

// The piece moved down until it stands on none of these.
function below(item, others) {
  const under = others.filter((other) => covers(item, other))
  return under.length ? below({ ...item, row: Math.max(...under.map((other) => other.row + other.rows)) }, others) : item
}

// The pieces with this one put where it is now: one of the same size it lands on changes places with it (`from`: where it
// was, null for a new one), any other in the way moves down. Null when that would need more rows than there are.
export function placed(items, item, from = null) {
  const put = fitted(item)
  const rest = items.filter((one) => one.id !== put.id)
  const hit = rest.filter((one) => covers(put, one))
  if (from && hit.length === 1 && hit[0].span === put.span && hit[0].rows === put.rows) {
    const swapped = { ...hit[0], col: from.col, row: from.row }
    const others = rest.filter((one) => one.id !== swapped.id)
    if (!others.some((one) => covers(swapped, one)) && !covers(put, swapped)) {
      return items.map((one) => (one.id === put.id ? put : one.id === swapped.id ? swapped : one))
    }
  }
  const settled = [put]
  for (const one of [...rest].sort((first, second) => first.row - second.row || first.col - second.col)) {
    const next = below(one, settled)
    if (next.row + next.rows - 1 > LAST_ROW) {
      return null
    }
    settled.push(next)
  }
  const byId = new Map(settled.map((one) => [one.id, one]))
  return items.some((one) => one.id === put.id) ? items.map((one) => byId.get(one.id)) : [...items.map((one) => byId.get(one.id)), put]
}

export const firstFreeRow = (items) => Math.max(0, ...items.map((item) => item.row + item.rows - 1)) + 1

// Which column and row a spot is over. `box`: the grid on the page, with `fromRight` where its first column is at the right, `tracks`: how high each of its rows is, `gap` between them.
export function cellAt(box, tracks, gap, usual, spot) {
  const along = box.fromRight ? box.right - spot.x : spot.x - box.left
  const col = within(Math.floor((along / (box.right - box.left)) * COLUMNS) + 1, 1, COLUMNS)
  let {top} = box
  let row = 1
  while (row < LAST_ROW && spot.y >= top + (tracks[row - 1] || usual) + gap) {
    top += (tracks[row - 1] || usual) + gap
    row += 1
  }
  return { col, row }
}

// Where on the page the cells of a piece are.
export function boxOfCells(box, tracks, gap, usual, item) {
  const width = (box.right - box.left + gap) / COLUMNS
  const edge = (row) => Array.from({ length: row - 1 }, (_, at) => (tracks[at] || usual) + gap).reduce((sum, height) => sum + height, box.top)
  const [begin, end] = [(item.col - 1) * width, ((item.col - 1 + item.span) * width) - gap]
  const across = box.fromRight ? { left: box.right - end, right: box.right - begin } : { left: box.left + begin, right: box.left + end }
  return { ...across, top: edge(item.row), bottom: edge(item.row + item.rows) - gap }
}
