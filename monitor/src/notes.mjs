// What the hub's log says about strangers and about what fails: each kind of event at once the first time, then counted and
// said once a minute, so that the owner sees that somebody guesses or why reports stop, and nothing can fill the log.
import { CLOCK_TIMERS } from './http-body.mjs'

const MINUTE_MS = 60 * 1000

// Gives a function that notes one event of a kind. `text` is said as it is, so it holds nothing a stranger wrote.
export function createNotes({ say, timers = CLOCK_TIMERS }) {
  const waiting = new Map() // kind -> { count, text } since it was last said
  const sayLater = (kind) => {
    const timer = timers.set(() => {
      const { count, text } = waiting.get(kind)
      if (count === 0) {
        waiting.delete(kind)
        return
      }
      say(`monitor: ${text} (${count} times in the last minute, this the last)`)
      sayLater(kind)
    }, MINUTE_MS)
    waiting.set(kind, { count: 0, text: '' })
    timer?.unref?.() // the hub does not stay up for it
  }
  return (kind, text) => {
    const seen = waiting.get(kind)
    if (seen) {
      seen.count += 1
      seen.text = text
    } else {
      say(`monitor: ${text}`)
      sayLater(kind)
    }
  }
}
