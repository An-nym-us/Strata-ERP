<script>
// A number that counts to its new value when it changes. With `arrive` it also counts when
// it is first drawn: from what was last drawn in the same `place`, or from zero. `show` turns
// the number into the text to draw (its decimals, its separators).
import { onBeforeMount, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import { countAt, recall, reducedMotion, remember } from './motion.js'

const TIME = 450 // milliseconds a count takes

export default {
  name: 'CountUp',
  props: { value: Number, show: Function, digits: { type: Number, default: 0 }, arrive: Boolean, place: { type: String, default: '' } },

  setup(props, { expose }) {
    expose({})
    // Nothing counts where nothing can be seen moving: the number is simply there.
    const still = () => reducedMotion() || (typeof document !== 'undefined' && document.hidden)
    const first = () => (props.arrive && !still() ? recall(props.place) : props.value)
    const drawn = ref(0)
    onBeforeMount(() => (drawn.value = first()))
    let frame = 0
    let late = null
    const stop = () => {
      cancelAnimationFrame(frame)
      clearTimeout(late)
    }
    const count = (from, to) => {
      stop()
      remember(props.place, to)
      if (still() || from === to || !Number.isFinite(from) || !Number.isFinite(to)) {
        drawn.value = to
        return
      }
      const started = performance.now()
      const step = (now) => {
        const part = (now - started) / TIME
        drawn.value = countAt(from, to, part, props.digits)
        if (part < 1) {
          frame = requestAnimationFrame(step)
        }
      }
      frame = requestAnimationFrame(step)
      late = setTimeout(() => (drawn.value = to), TIME + 200) // should the frames never come, the number is still right
    }
    watch(
      () => props.value,
      (next) => count(Number(drawn.value), next),
    )
    onMounted(() => count(drawn.value, props.value))
    onBeforeUnmount(stop)
    return { drawn }
  },
}
</script>

<template>
  <span>{{ show ? show(drawn) : drawn }}</span>
</template>
