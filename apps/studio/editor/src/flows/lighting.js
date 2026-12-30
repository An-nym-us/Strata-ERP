// The path of a try lights up, one card after the other; all at once for whoever asked their system for less motion.
import { reducedMotion } from '@client/shared/motion.js'

const PAUSE = 420 // milliseconds from one card to the next

// Counts up to `many` with `show(count)`. Gives what ends it at once.
export function lightUp(many, show) {
  let timer = 0
  let count = 0
  const next = () => {
    count = reducedMotion() ? many : count + 1
    show(count)
    timer = count < many ? setTimeout(next, PAUSE) : 0
  }
  next()
  return () => clearTimeout(timer)
}
