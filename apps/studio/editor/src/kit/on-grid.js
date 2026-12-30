// Dragging and stretching parts on a grid of twelve columns with the pointer, on a web page as on a dashboard. What lands where is
// worked out in grid.js.
import { notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { takeUp } from './dragging.js'
import { boxOfCells, cellAt, fitted } from './grid.js'

// What is to be known of a grid on the page. `boxOf(element)`: where an element is, in the measure the pointer is told in; `usual`:
// how high a row is that nothing stands in. On a phone everything stands in one column.
export function gridFrom(element, { boxOf, fromRight, usual }) {
  const style = element.ownerDocument.defaultView.getComputedStyle(element)
  return {
    grid: { ...boxOf(element), fromRight },
    tracks: style.gridTemplateRows.split(' ').map(parseFloat).filter(Number.isFinite),
    gap: parseFloat(style.rowGap) || 0,
    usual,
    columns: style.display === 'grid' ? style.gridTemplateColumns.split(' ').length : 1,
  }
}

// `seen` is what the canvas draws from: { over: what is outlined under the pointer, near: the id of the grid it is over, landing:
// { box } where the part would stand }. `gridAt(spot)` gives the grid there, { id, ...gridFrom() }, or null; `spotOf(event)` where
// the pointer is; `scroller()` the element that scrolls; `put(grid, part, from)` puts it there, false where there is no room.
export function useGrid({ seen, gridAt, spotOf, scroller, put }) {
  const cellOf = (on, spot) => cellAt(on.grid, on.tracks, on.gap, on.usual, spot)
  const landingOf = (on, part) => ({ grid: on.id, part, box: boxOfCells(on.grid, on.tracks, on.gap, on.usual, part) })
  const putThere = (...what) => put(...what) || notify(t('There is no room for it here.'))
  const end = () => Object.assign(seen, { landing: null, near: '' })

  // What takeUp() needs to drag a part: a new one from the panel, or one that is there (`from`: where it was, given to `put`), held
  // at `hold`: so many columns from where it begins and rows from its top.
  const dragOf = (part, name, from = null, hold = { col: 0, row: 0 }) => ({
    name,
    scroll: scroller(),
    move(event) {
      const spot = spotOf(event)
      const on = gridAt(spot)
      seen.over = null
      seen.near = on ? on.id : ''
      if (!on || on.columns < 2) {
        seen.landing = null
        return
      }
      const cell = cellOf(on, spot)
      seen.landing = landingOf(on, fitted({ ...part, col: cell.col - hold.col, row: cell.row - hold.row }))
    },
    drop: () => seen.landing && putThere(seen.landing.grid, seen.landing.part, from),
    end,
  })
  // Where in a part the pointer took hold of it.
  const holdOf = (on, part, spot) => {
    const { col, row } = cellOf(on, spot)
    return { col: Math.max(0, col - part.col), row: Math.max(0, row - part.row) }
  }
  // Pulling an edge of a part: `wide` and `high` say which way it goes.
  function stretch(event, on, part, wide, high) {
    let next = part
    takeUp(event, {
      name: '',
      scroll: scroller(),
      move(now) {
        const cell = cellOf(on, spotOf(now))
        next = fitted({ ...part, span: wide ? Math.min(Math.max(1, cell.col - part.col + 1), 13 - part.col) : part.span, rows: high ? Math.max(1, cell.row - part.row + 1) : part.rows })
        Object.assign(seen, { near: on.id, landing: landingOf(on, next) })
      },
      drop: () => putThere(on.id, next, null),
      end,
    })
  }
  return { dragOf, holdOf, stretch }
}
