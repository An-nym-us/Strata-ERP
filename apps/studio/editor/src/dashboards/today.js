// The day it is for whoever has a dashboard on the screen, as a reader's page and the canvas in Studio alike count with it.
import { onBeforeUnmount, onMounted, ref } from 'vue'

import { todayFace } from './periods.js'

const LOOK_AGAIN = 30000 // milliseconds until the clock is looked at again: "today" is another day after midnight

// todayFace() as a ref, as long as the component is there that asks for it.
export function useToday() {
  const today = ref(todayFace())
  let clock = 0
  onMounted(() => {
    clock = setInterval(() => (today.value = todayFace()), LOOK_AGAIN)
  })
  onBeforeUnmount(() => clearInterval(clock))
  return today
}
