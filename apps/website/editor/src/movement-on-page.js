// The page stands still in the editor. What the picked section or piece does when it comes into view is shown once, when it is
// chosen and when somebody asks for it: the classes a visitor's page has are put on, and taken away again.
import { movementsOf } from './movement.js'

const LONGEST_MOVEMENT = 3000 // milliseconds: the longest delay, and the movement itself

// `page` is what usePage() gives.
export function useMovement({ site, page }) {
  let moving = [] // [element, the classes it was given]
  let ending = null
  function endMovement() {
    clearTimeout(ending)
    moving.forEach(([element, classes]) => element.classList.remove(...classes))
    moving = []
  }
  function showMovement() {
    endMovement()
    const section = site.pickedSection()
    const part = section && page.inside().querySelector(`[data-section="${CSS.escape(section.id)}"]`)
    if (!part) {
      return
    }
    for (const { item, classes } of movementsOf(section, site.pickedItem(), site.phoneOrder(section))) {
      const piece = item && part.querySelector(`[data-item="${CSS.escape(item)}"]`)
      moving.push(...(piece ? [[piece, [...classes, 'seen']]] : item ? [] : [[part, classes], [part.querySelector('.grid'), ['seen']]]))
    }
    part.getBoundingClientRect() // the browser looks at them without the classes first, or a second time would show nothing
    moving.forEach(([element, classes]) => element.classList.add(...classes))
    ending = setTimeout(() => {
      endMovement()
      page.measure()
    }, LONGEST_MOVEMENT)
  }
  return { showMovement, endMovement }
}
