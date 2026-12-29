// What a sheet over a phone's screen answers to besides its own buttons: the phone's Back closes the sheet on top and
// leaves the page where it is, and a finger drags a sheet down to put it away (DialogBox.vue).
import { onBeforeUnmount, onMounted, ref } from 'vue'

import { device } from './device.js'
import { reducedMotion } from './motion.js'

export const DRAG_AWAY = 90 // pixels a sheet is dragged down before letting go closes it; less and it springs back
export const LEAVE_MS = 180 // how long a sheet takes to slide out of sight, as --dur-sheet in the styles

const open = [] // the sheets shown, the one on top last: what closes each
let entries = null // the router's history
let settled = null // where the screen shown stands in the browser's history
let stood = null // where the browser stands: a step ahead of the screen while the router still asks whether it may be left
let doubled = false // the page shown has a second entry, made for a sheet, over the one it was opened at
let returning = false // the way back to the page a sheet stands over is under way

// The router numbers its entries in the browser's history; how far a step went is the difference.
const positionOf = (state) => (state && typeof state.position === 'number' ? state.position : null)

// Back has come to the entry a page was opened at, with the page still shown. Its address may be another by now (a new record
// was saved, the next one looked at): the entry gets it, or the router would open what was there before.
function sameAddress(state) {
  window.history.replaceState({ ...state, current: entries.location }, '', entries.createHref(entries.location))
}

function backPressed(event) {
  if (returning) {
    returning = false
    event.stopImmediatePropagation()
    return
  }
  const close = open[open.length - 1]
  const now = positionOf(event.state)
  const before = stood
  stood = now
  if (!close && doubled && now === settled - 1) {
    sameAddress(event.state)
    return
  }
  // Where the screen stands is no press of Back: the router was refused, and takes the browser back there itself.
  if (!close || before === null || now === null || now === before || now === settled) {
    return
  }
  // Before the router hears of it: it would show another page, and a form left with changes would be saved.
  event.stopImmediatePropagation()
  returning = true
  stood = before
  window.history.go(before - now)
  close()
}

// Called once, before the router is made, so that this listener is asked first.
export function followBack() {
  window.addEventListener('popstate', backPressed, true)
}

const settle = () => {
  settled = positionOf(window.history.state)
  stood = settled
  doubled = Boolean(window.history.state && window.history.state.doubled) // kept in the entry: the page may be loaded anew on it
}

// Called once the router is made: where a screen stands is known when the router has gone there.
export function followRouter(router, history) {
  entries = history
  router.afterEach((to, from, failure) => failure || settle())
}

// `close` is what Back does while the sheet is on top; gives what takes it off again. On the first page of a tab (a link in
// an email) Back would leave Strata and what was typed with it: there the page gets a second entry for Back to go from. It
// stays, so that after the sheet is closed one press of Back shows the same page.
export function openSheet(close) {
  if (entries && stood === settled && window.history.state && window.history.state.back === null) {
    entries.push(entries.location, { doubled: true })
    settle()
  }
  open.push(close)
  return () => open.includes(close) && open.splice(open.indexOf(close), 1)
}

// How a sheet comes, is dragged and goes on a phone; anywhere else `leave` closes at once and the rest does nothing.
// `card` is the sheet's element, `close` says it is closed (its owner takes it away), `busy` whether it may not be.
export function useSheet(card, close, busy) {
  const leaving = ref(false)
  const dragging = ref(false) // it is where the finger is, not on its way there
  let release = null
  let from = null // where the finger came down
  let waiting = 0
  const shift = (by) => card.value && card.value.style.setProperty('--dragged', `${by}px`)
  // Its owner may keep it (what is in it could not be saved): then it comes up again, once that is known.
  const comeBack = () => {
    if (busy()) {
      waiting = setTimeout(comeBack, 60)
      return
    }
    leaving.value = false
    shift(0)
  }
  const leave = () => {
    if (busy() || leaving.value) {
      return
    }
    if (!device.phone || reducedMotion()) {
      close()
      return
    }
    leaving.value = true
    waiting = setTimeout(() => {
      close()
      waiting = setTimeout(comeBack)
    }, LEAVE_MS)
  }
  const dragStart = (event) => {
    if (device.phone && !event.target.closest('button, a, input')) {
      from = event.clientY
      dragging.value = true
      event.currentTarget.setPointerCapture?.(event.pointerId)
    }
  }
  const dragMove = (event) => from !== null && shift(Math.max(0, event.clientY - from))
  const dragEnd = (event) => {
    if (from === null) {
      return
    }
    const far = event.type !== 'pointercancel' && event.clientY - from > DRAG_AWAY
    from = null
    dragging.value = false
    if (far && !busy()) {
      leave()
    } else {
      shift(0)
    }
  }
  onMounted(() => device.phone && (release = openSheet(leave)))
  onBeforeUnmount(() => {
    clearTimeout(waiting)
    if (release) {
      release()
    }
  })
  return { leaving, dragging, leave, dragStart, dragMove, dragEnd }
}
