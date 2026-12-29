// Picking rows of a list. With a mouse the tick box shows on the row it is over and on every row once one is picked.
// With a finger there is no tick box until a long press picks a row; while some are picked a tap picks or drops a row
// instead of opening it, as phone lists do.
import { device } from '../shared/device.js'

export const HOLD_MS = 500 // how long a finger rests on a row to pick it

// The menu a long press opens on some phones: not over a row being picked. The right button of a mouse keeps its own.
export const noMenu = (event) => device.touch && event.preventDefault()

export function usePicking(toggle, picking) {
  let timer = null
  let held = false
  // A finger comes down on a row: held long enough, the row is picked.
  const hold = (id, event) => {
    if (event.pointerType === 'mouse' || !device.touch) {
      return
    }
    held = false
    clearTimeout(timer)
    timer = setTimeout(() => {
      held = true
      toggle(id)
    }, HOLD_MS)
  }
  const letGo = () => clearTimeout(timer)
  // Whether a tap on a row was picking: the end of a long press, or a tap on a touch screen while some are picked.
  const tookTap = (id) => {
    if (held) {
      held = false
      return true
    }
    if (device.touch && picking.value) {
      toggle(id)
      return true
    }
    return false
  }
  return { hold, letGo, tookTap }
}
