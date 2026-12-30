// The order of what one press did, as the page shows it: a tree of steps, each a function, a question to the server or the server's
// answer to one. What runs again and again in a loop is one step with how many times it ran.
export const MOST_STEPS = 6000 // that the page is given of one press

// Makes steps of what the server records of a request, as it comes: add([function, microseconds, ...]), with 0 where the one at work
// ended. `start`: when the request began, on the browser's clock. `count` is how many functions it was told of.
export function serverRecording(start) {
  const top = { children: [] }
  const open = [top]
  return {
    children: top.children,
    count: 0,
    add(recorded) {
      for (let at = 0; at < recorded.length; at += 2) {
        const [call, time] = [recorded[at], start + recorded[at + 1]]
        if (call === 0) {
          const ended = open.length > 1 ? open.pop() : null
          if (ended) {
            ended.took = time - ended.time
          }
        } else {
          const step = { call, time, took: null, times: 1, children: [] }
          open.at(-1).children.push(step)
          open.push(step)
          this.count += 1
        }
      }
    },
  }
}

const isSame = (one, other) => one.call !== undefined && one.call === other.call

// Puts steps of the same function together: those right after one another, or, inside a step that is several already (`loose`), any.
function folded(steps, loose) {
  const out = []
  const known = new Map()
  for (const step of steps) {
    const before = loose ? known.get(step.call) : out.at(-1)
    if (before && isSame(before, step)) {
      before.times += step.times
      before.took = before.took === null || step.took === null ? before.took ?? step.took : before.took + step.took
      before.children = before.children.concat(step.children)
    } else {
      const own = { ...step, children: [...step.children] }
      out.push(own)
      if (step.call !== undefined) {
        known.set(step.call, own)
      }
    }
  }
  return out.map((step) => ({ ...step, children: folded(step.children, step.times > 1) }))
}

// The steps the page asked for: those of functions `isShown` says no to are left out, and what they called takes their place.
const lifted = (steps, isShown) => steps.flatMap((step) => {
  const children = lifted(step.children, isShown)
  return step.call === undefined || isShown(step.call) ? [{ ...step, children }] : children
})

// The tree as a list, each step after the one before it: { step, depth, parent, ...}. `parent`: the step that called it, 0 for none.
export function listed(steps, { isShown = () => true, most = MOST_STEPS } = {}) {
  const out = []
  const add = (step, depth, parent) => {
    if (out.length >= most) {
      return
    }
    const { children, ...own } = step
    out.push({ ...own, step: out.length + 1, depth, parent })
    const mine = out.length
    children.forEach((one) => add(one, depth + 1, mine))
  }
  folded(lifted(steps, isShown), false).forEach((one) => add(one, 0, 0))
  return out
}
