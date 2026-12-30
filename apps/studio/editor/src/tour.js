// The first look around in a side of Studio: the steps the side has for it (`help.tour`, kit.js), which of them somebody is at, and when it
// comes and goes. It comes by itself once in a browser, and from the window "Help" at any time. TourStrip.vue shows it.
import { computed, onBeforeUnmount, reactive, shallowRef, watch } from 'vue'

const SHOWN = 'studio.shown' // in the browser: the keys of the tours that were there, as JSON
const PAUSE = 900 // milliseconds "That is it." is read before the next step, and until it is looked at again whether one can go on
const TYPED_IN = 'input, textarea, select, [contenteditable]'
const ROOM = 4 // pixels between a thing and the ring around it

// Notes in this browser that the tour with this key was there; whether it is new to it. Where nothing can be read or noted it never is:
// a tour that does not come is better than one that comes each time.
function isNewHere(key) {
  try {
    const shown = JSON.parse(localStorage.getItem(SHOWN) || '[]')
    const isNew = !shown.includes(key)
    if (isNew) {
      localStorage.setItem(SHOWN, JSON.stringify([...shown, key]))
    }
    return isNew
  } catch {
    return false
  }
}

// Somebody is typing, or answers a window, also one the panel opened. The next step waits: its words would come while nobody looks, and
// it may open the panel, which moves the page under their hands.
const isInTheMiddle = () => Boolean(document.querySelector('.dialog') || document.activeElement?.closest(TYPED_IN))

// `openSide()`: the side that is open; `isOpen()`: whether something is worked on in it; `isAway()`: whether something else is before the
// eyes, a window or the preview. Gives { isOn, at: the number of the step, from 0, steps, step: that one, isDone: it was done just now,
// isHeld: and it goes on only once somebody is through with what they are doing, start(), toNext(), leave() }.
export function useTour({ openSide, isOpen, isAway }) {
  const began = shallowRef({ address: '', known: null }) // the thing that was open when the step began, and what the step noted then
  let timer = 0
  const planned = () => openSide()?.help?.tour?.steps || []
  const tour = reactive({
    isOn: false,
    at: 0,
    isDone: false,
    isHeld: false,
    steps: computed(planned),
    step: computed(() => planned()[tour.at]),
  })

  function begin(at) {
    clearTimeout(timer)
    Object.assign(tour, { isOn: true, at, isDone: false, isHeld: false })
    began.value = { address: openSide().address, known: tour.step.begin?.() }
  }
  function leave() {
    clearTimeout(timer)
    tour.isOn = false
  }
  const toNext = () => (tour.at + 1 < tour.steps.length ? begin(tour.at + 1) : leave())
  function goOn() {
    tour.isHeld = !isOpen() || Boolean(isAway()) || isInTheMiddle()
    if (tour.isHeld) {
      timer = setTimeout(goOn, PAUSE)
    } else {
      toNext()
    }
  }
  // Also where it was there already. It is noted all the same, so that it does not come by itself afterwards.
  function start() {
    const { key, steps } = openSide().help.tour
    if (steps.length) {
      isNewHere(key)
      begin(0)
    }
  }

  // What was done stays done, also when it is undone. Another thing that was opened is no deed: the step begins anew with what is there.
  const isAtIt = () => tour.isOn && !tour.isDone && isOpen()
  watch(
    () => isAtIt() && began.value.address === openSide().address && Boolean(tour.step.isDone?.(began.value.known)),
    (isDone) => {
      if (isDone) {
        tour.isDone = true
        timer = setTimeout(goOn, PAUSE)
      }
    },
  )
  watch(
    () => isAtIt() && began.value.address !== openSide().address,
    (isElsewhere) => isElsewhere && begin(tour.at),
  )
  watch(
    () => !tour.isOn && isOpen() && !isAway() && planned().length > 0,
    (canCome) => canCome && isNewHere(openSide().help.tour.key) && begin(0),
  )
  watch(openSide, leave, { flush: 'sync' })
  onBeforeUnmount(() => clearTimeout(timer))
  return Object.assign(tour, { start, toNext, leave })
}

// Where in the window the ring around the first thing that fits `selector` stands: { left, top, width, height } in pixels, null where
// nothing of it is in sight. Of the page only what shows of it between the bar and the panel gets one.
export function ringAround(selector) {
  const thing = document.querySelector(selector)
  if (!thing) {
    return null
  }
  const [box, frame] = [thing, thing.closest('.st-canvas, .st-panel') || thing].map((one) => one.getBoundingClientRect())
  const [left, top] = [Math.max(box.left, frame.left, 0), Math.max(box.top, frame.top, 0)]
  const [right, bottom] = [Math.min(box.right, frame.right, innerWidth), Math.min(box.bottom, frame.bottom, innerHeight)]
  if (right <= left || bottom <= top) {
    return null
  }
  const [from, above] = [Math.max(left - ROOM, 0), Math.max(top - ROOM, 0)]
  return { left: from, top: above, width: Math.min(right + ROOM, innerWidth) - from, height: Math.min(bottom + ROOM, innerHeight) - above }
}
