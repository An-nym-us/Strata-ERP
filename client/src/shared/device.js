// What the screen is, in one place: a phone when the window is 760 pixels wide or less, and touch when the pointer is
// coarse or there is no hover. Everything that behaves differently for a phone or a finger asks this module, and the
// phone and touch rules in styles/phone.css, phone-screens.css and touch.css are keyed by the two classes it puts on the
// root element. A different answer to the owner's questions changes the numbers and questions here and the rules in those
// three style sheets, nowhere else.
import { reactive } from 'vue'

export const device = reactive({
  phone: false, // the window is 760 pixels wide or less
  touch: false, // the pointer is coarse, or there is no hover (a finger, not a mouse)
})

// The questions the browser is asked. The phone's width is the answer to "Is 768 a phone layout or a tablet layout?";
// the touch pair is the answer to "Should larger targets apply only to touch devices or everywhere?".
const QUESTIONS = {
  phone: '(max-width: 760px)',
  touch: '(pointer: coarse), (hover: none)',
}

let following = false

// Keeps the root's classes in step with what the screen is now, so those styles follow a resize or a turned tablet.
function paintDevice() {
  if (typeof document === 'undefined' || !document.documentElement) {
    return
  }
  document.documentElement.classList.toggle('is-phone', device.phone)
  document.documentElement.classList.toggle('is-touch', device.touch)
}

// Reads what the screen is and follows its changes. main.js calls it once, before the first screen is drawn.
export function followDevice() {
  if (following || typeof globalThis.matchMedia !== 'function') {
    return
  }
  following = true
  for (const [kind, question] of Object.entries(QUESTIONS)) {
    const asked = globalThis.matchMedia(question)
    const read = () => {
      device[kind] = Boolean(asked.matches)
      paintDevice()
    }
    read()
    if (typeof asked.addEventListener === 'function') {
      asked.addEventListener('change', read)
    }
  }
}
