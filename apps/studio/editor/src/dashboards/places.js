// Where the tiles of a dashboard go by themselves: a new one that was clicked, and those under one that is taken off.
import { COLUMNS, LAST_ROW, placed } from '../kit/grid.js'

// Whether a tile stands at a place without another one making room.
const isFree = (others, tile) => Boolean(placed(others, tile)?.every((one, at) => at === others.length || one === others[at]))

// The first place that is large enough for a tile, row by row, { col, row }; null where there is none.
export function firstRoom(items, tile) {
  for (let row = 1; row + tile.rows - 1 <= LAST_ROW; row += 1) {
    for (let col = 1; col + tile.span - 1 <= COLUMNS; col += 1) {
      if (isFree(items, { ...tile, col, row })) {
        return { col, row }
      }
    }
  }
  return null
}

const shareColumns = (one, other) => one.col < other.col + other.span && other.col < one.col + one.span

// The tiles without this one. What stood under it moves up into the hole, and what stood under that behind it: by no more rows than
// the tile had, so that a gap somebody left stays, and only as far as nothing is in the way.
export function withoutTile(items, gone) {
  let left = items.filter((one) => one.id !== gone.id)
  const moving = [gone]
  const under = left.filter((one) => one.row >= gone.row + gone.rows).sort((one, other) => one.row - other.row)
  for (const tile of under) {
    const others = left.filter((one) => one.id !== tile.id)
    let { row } = tile
    while (moving.some((one) => shareColumns(one, tile)) && row > 1 && tile.row - row < gone.rows && isFree(others, { ...tile, row: row - 1 })) {
      row -= 1
    }
    if (row < tile.row) {
      moving.push(tile)
      left = left.map((one) => (one.id === tile.id ? { ...tile, row } : one))
    }
  }
  return left
}
