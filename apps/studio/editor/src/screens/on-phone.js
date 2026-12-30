// The preview of a form on a phone is the phone's own: one column, each label over its field. The client's styles for it hang on the
// class `is-phone` (client/src/shared/device.js), which Studio does without: on the glass a form keeps the two columns a computer has.
import { onBeforeUnmount, watch } from 'vue'

const PHONE = '(max-width: 760px)' // the question device.js asks

// `isShown()`: whether such a preview is open.
export function useOnPhone(isShown) {
  let asked = null // the browser's answer, as long as one is
  const paint = () => document.documentElement.classList.toggle('is-phone', asked.matches)
  const stop = () => {
    if (asked) {
      asked.removeEventListener('change', paint)
      document.documentElement.classList.remove('is-phone')
      asked = null
    }
  }
  const start = () => {
    asked = matchMedia(PHONE)
    asked.addEventListener('change', paint)
    paint()
  }
  watch(isShown, (on) => (on ? start() : stop()), { immediate: true })
  onBeforeUnmount(stop)
}
