// The panel folded away and opened again. A narrow window begins with it folded, so that what is arranged is seen first; whoever
// picks something there gets the panel, as does a side that asks for it (`panelAsked`, kit.js), and what was picked stays in sight beside it.
import { onBeforeUnmount, onMounted, ref, watch } from 'vue'

const NARROW = '(max-width: 900px)'
const PICKED = '.st-picked, .picked' // how the canvas of a side marks what is picked
const SECOND_PRESS = 500 // milliseconds in which the second press of a double click comes, as Windows has it

// `canvas`: a ref of the element what is arranged scrolls in; `openSide()`: the side that is open.
export function useFolding(canvas, openSide) {
  const folded = ref(false)
  const fresh = ref(false) // it has just opened, and a press that was meant for what stood there before does nothing in it
  let opening = 0
  let settling = 0
  let isDown = false // a mouse button or a finger
  const isPicked = () => Boolean(openSide()?.picked)
  // Nothing moves under the pointer while a second press may still come, which would be on something else then.
  const openSoon = () => {
    clearTimeout(opening)
    opening = setTimeout(() => {
      if (isDown) {
        openSoon()
      } else if (isPicked() && !openSide().looking) {
        folded.value = false
      }
    }, SECOND_PRESS)
  }
  // After a press on the canvas, which has picked by then. The links above a screen lead to another one.
  const showPicked = (event) => {
    if (folded.value && isPicked() && !openSide().looking && !event.target.closest('nav')) {
      openSoon()
    }
  }
  // A side that wants its panel seen, for a press on the page that something in the panel answers, finds it open.
  watch(
    () => [openSide(), openSide()?.panelAsked],
    ([side, asked], [before, askedBefore]) => {
      if (side === before && asked !== askedBefore) {
        folded.value = false
      }
    },
  )
  watch(folded, (isFolded) => {
    clearTimeout(opening)
    clearTimeout(settling)
    fresh.value = !isFolded
    settling = setTimeout(() => (fresh.value = false), SECOND_PRESS)
  })
  // The canvas has another size, as when the panel has opened: what the glass shows is measured before the next drawing.
  const sizes = () =>
    new ResizeObserver(() => {
      requestAnimationFrame(() => {
        if (isPicked()) {
          canvas.value?.querySelector(PICKED)?.scrollIntoView({ block: 'nearest', inline: 'nearest' })
        }
      })
    })

  let narrow = null
  let watching = null
  const follow = () => {
    folded.value = narrow.matches && !isPicked()
  }
  const watchCanvas = () => {
    watching.disconnect()
    if (canvas.value) {
      watching.observe(canvas.value)
    }
  }
  const press = () => (isDown = true)
  const letGo = () => (isDown = false)
  const PRESSES = { pointerdown: press, pointerup: letGo, pointercancel: letGo }
  onMounted(() => {
    Object.entries(PRESSES).forEach(([name, work]) => addEventListener(name, work, true))
    narrow = matchMedia(NARROW)
    narrow.addEventListener('change', follow)
    follow()
    watching = sizes()
    watch(canvas, watchCanvas, { immediate: true }) // it is there once somebody is logged in
  })
  onBeforeUnmount(() => {
    Object.entries(PRESSES).forEach(([name, work]) => removeEventListener(name, work, true))
    clearTimeout(opening)
    clearTimeout(settling)
    narrow.removeEventListener('change', follow)
    watching.disconnect()
  })
  return { folded, fresh, showPicked }
}
