// Taking something up and letting it go: a press that moves less than a few pixels stays a click. And what a press on a sheet of glass
// does, by a mouse or a pen and by a finger.
const FAR = 6 // pixels the pointer moves before it is a drag
const EDGE = 48 // pixels from the edge of the page where it begins to scroll by itself

// How far the page scrolls by itself at each drawing while the pointer is there: 0 away from its upper and its lower edge.
function scrollStep(box, { clientX, clientY }) {
  if (clientX <= box.left || clientX >= box.right) {
    return 0
  }
  return clientY > box.bottom - EDGE ? 10 : clientY < box.top + EDGE ? -10 : 0
}

// Begins with a pointerdown. `what`: { name: shown beside the pointer, scroll: the element that scrolls, start(), move(event),
// drop(event), end() }; `drop` is called only when it was let go rather than given up, `end` always.
export function takeUp(event, what) {
  if (event.button) {
    return
  }
  const from = { x: event.clientX, y: event.clientY }
  let ghost = null
  let last = event
  let turning = 0
  const scroll = () => {
    const step = what.scroll ? scrollStep(what.scroll.getBoundingClientRect(), last) : 0
    if (step) {
      what.scroll.scrollTop += step
      what.move(last)
    }
    turning = requestAnimationFrame(scroll)
  }
  const begin = () => {
    ghost = document.createElement('div')
    ghost.className = 'st-ghost'
    ghost.textContent = what.name
    document.body.append(ghost)
    document.body.classList.add('st-dragging')
    if (what.start) {
      what.start()
    }
    scroll()
  }
  const move = (now) => {
    last = now
    if (!ghost && Math.hypot(now.clientX - from.x, now.clientY - from.y) < FAR) {
      return
    }
    if (!ghost) {
      begin()
    }
    now.preventDefault()
    ghost.style.transform = `translate(${now.clientX + 14}px, ${now.clientY + 12}px)`
    what.move(now)
  }
  const listening = new AbortController() // until it is let go or given up
  const stop = (now) => {
    listening.abort()
    cancelAnimationFrame(turning)
    if (!ghost) {
      return
    }
    ghost.remove()
    document.body.classList.remove('st-dragging')
    if (now.type === 'pointerup') {
      what.drop(now)
    }
    what.end()
    // The click that follows a drag is not one.
    const swallow = (click) => click.stopPropagation()
    addEventListener('click', swallow, { capture: true, once: true })
    setTimeout(() => removeEventListener('click', swallow, true), 0)
  }
  const giveUp = (key) => {
    if (key.key === 'Escape') {
      key.stopPropagation()
      stop(key)
    }
  }
  const { signal } = listening
  addEventListener('pointermove', move, { passive: false, signal })
  addEventListener('pointerup', stop, { signal })
  addEventListener('pointercancel', stop, { signal })
  addEventListener('keydown', giveUp, { capture: true, signal })
}

// What the glass over a page does with a press. A mouse or a pen picks what is there and drags it in one go. A finger picks with a tap,
// since a wipe scrolls, and drags what was picked before by its frame (.loose), where the browser does not scroll (studio.css).
// `pick(event)`: picks what is there and gives it; `drag(event, what)`: takes it up; `picked()`: what is picked now. Two may be left
// out, both together: `known()`: what is picked now as a text, '' while nothing is; `again(event)`: a click on what was picked before
// it, which was not the end of a drag.
export function glassPresses({ pick, drag, picked, known = () => '', again }) {
  let pressedBy = '' // 'mouse', 'pen' or 'touch'; '' once something else was pressed
  let isAgain = false // what was pressed last was picked already
  const forget = () => {
    pressedBy = ''
    isAgain = false
  }
  const choose = (event) => {
    const before = known()
    const what = pick(event)
    isAgain = Boolean(before) && known() === before
    return what
  }
  return {
    press(event) {
      forget()
      pressedBy = event.pointerType
      addEventListener('pointerdown', forget, { capture: true, once: true })
      if (pressedBy !== 'touch') {
        drag(event, choose(event))
      } else if (event.target.closest('.loose')) {
        drag(event, picked())
      }
    },
    tap(event) {
      if (pressedBy === 'touch') {
        forget()
        choose(event)
      }
      if (isAgain) {
        isAgain = false
        again(event)
      }
    },
    // For touchmove, which a pen tells as well: the browser would scroll with it instead of letting it drag.
    hold(event) {
      if (pressedBy === 'pen') {
        event.preventDefault()
      }
    },
  }
}
