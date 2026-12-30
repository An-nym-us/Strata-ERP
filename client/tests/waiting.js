// How tests wait for what is under way, do something so many times, and put back what something of their own took the place
// of. For the client's tests, those of the apps' editors and the monitor's.
import { inTurn, untilGiven } from '../src/shared/in-turn.js'

// How long a test waits for what must come: long enough for a computer that is busy with everything else.
const PATIENCE_MS = 120 * 1000

// The next turn of the program: what was ready before, and the drawing that follows from it, is done by then.
export const nextTurn = () =>
  new Promise((done) => {
    setImmediate(done)
  })

// Does `work(at)` so many times, one after the other, and gives what each gave.
export const doTimes = (count, work) => inTurn(Array.from({ length: count }, (_, at) => at), (at) => work(at))

// Lets so many turns go by, where nothing says that all has come to rest.
export const passTurns = (count) => doTimes(count, nextTurn)

// Lets every promise go on that waits only for others, so many steps deep: no timer and no other thread gets its turn.
export const settlePromises = (steps) => doTimes(steps, () => Promise.resolve())

// Waits until `holds()`. `what` says what did not come, should it never: the condition as it is written, if nothing else.
export async function waitUntil(holds, what = String(holds)) {
  const end = performance.now() + PATIENCE_MS
  await untilGiven(async () => {
    if (holds()) {
      return true
    }
    if (performance.now() > end) {
      throw new Error(`waited in vain: ${what}`)
    }
    await nextTurn()
    return false
  })
}

// Remembers what `target` has under these names, and gives the function that puts it back after a test's own took its place.
export function rememberValues(target, ...names) {
  const before = names.map((name) => [name, Object.getOwnPropertyDescriptor(target, name)])
  return () => {
    for (const [name, had] of before) {
      if (had) {
        Object.defineProperty(target, name, had)
      } else {
        delete target[name]
      }
    }
  }
}
