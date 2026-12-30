// What the traced client and server told, put together: an action for each press, with all it led to in the browser and, under each
// question to the server, in the server.
import { serverRecording } from './steps.mjs'

const KEPT = 60 // presses; the oldest is forgotten
const MOST_EARLY = 100 // pieces of a recording kept until the page tells of its question
const KEPT_BACKGROUND = 20 // of what ran by itself

export function createActions() {
  const actions = new Map()
  const asked = new Map() // the number of a question to the server -> { action, step }
  const early = new Map() // what a server said of a question the page has not told of yet

  function forget() {
    for (const isBackground of [false, true]) {
      const some = [...actions.values()].filter((one) => (one.kind === 'background') === isBackground)
      for (const { id } of some.slice(0, Math.max(0, some.length - (isBackground ? KEPT_BACKGROUND : KEPT)))) {
        actions.delete(id)
        for (const [question, { action }] of asked) {
          if (action.id === id) {
            asked.delete(question)
          }
        }
      }
    }
  }

  const holders = new Map() // the number of a step -> its action, while the step is at work

  // Puts a step under the one that called it: its action, or null where that is forgotten.
  function add(root, under, step) {
    const action = actions.get(root)
    if (!action) {
      return null
    }
    const above = action.steps.get(under)
    ;(above ? above.children : action.top).push(step)
    action.steps.set(step.id, step)
    action.count += step.call === undefined ? 0 : 1
    action.last = Math.max(action.last, step.time)
    holders.set(step.id, action)
    return action
  }
  // The step `id` ended: its action, or null.
  function ended(id, time) {
    const action = holders.get(id)
    const step = action?.steps.get(id)
    holders.delete(id)
    if (!step) {
      return null
    }
    step.took = time - step.time
    action.last = Math.max(action.last, time)
    return action
  }

  // Each kind of thing the page tells. All of them give the action that is different now, or null.
  const take = {
    root({ id, kind, label, where, time }) {
      const action = { id, kind, label, where, time, last: time, count: 0, asks: [], steps: new Map(), top: [] }
      actions.set(id, action)
      forget()
      return action
    },
    enter({ id, root, under, call, time }) {
      return add(root, under, { id, call, time, took: null, times: 1, children: [] })
    },
    ask({ id, root, under, method, path, time }) {
      const step = { id, ask: `${method} ${path}`, time, took: null, times: 1, status: null, children: [] }
      const action = add(root, under, step)
      if (action) {
        action.asks.push(step)
        asked.set(id, { action, step })
        early.get(id)?.forEach((said) => said())
        early.delete(id)
      }
      return action
    },
    leave: ({ id, time }) => ended(id, time),
    answered({ id, status, time }) {
      const known = asked.get(id)
      if (known) {
        known.step.status = status
        known.step.took = time - known.step.time
        known.action.last = Math.max(known.action.last, time)
      }
      return known ? known.action : null
    },
  }

  return {
    // What the page says: the actions that are different now.
    hear(events) {
      const changed = new Set()
      for (const event of events) {
        const action = Object.hasOwn(take, event.what) ? take[event.what](event) : null
        if (action) {
          changed.add(action)
        }
      }
      return [...changed]
    },
    // What a server recorded of the question `request` since the last time: the action, or null.
    answer({ request, start, recorded, leftOut }) {
      const known = asked.get(request)
      if (!known) {
        early.set(request, [...(early.get(request) || []), () => this.answer({ request, start, recorded, leftOut })].slice(-MOST_EARLY))
        return null
      }
      const { action, step } = known
      known.recording ??= serverRecording(Math.max(start, step.time)) // two clocks: the server never begins before it was asked
      known.recording.add(recorded)
      step.children = known.recording.children
      step.inServer = known.recording.count
      step.leftOut = leftOut
      return action
    },
    get: (id) => actions.get(id) || null,
    // The newest action that began on the same thing of the screen.
    lastFrom: (where, label) => [...actions.values()].filter((one) => one.where && where && one.kind === 'click' && one.where.element === where.element && one.label === label).at(-1) || null,
    all: () => [...actions.values()],
    clear() {
      actions.clear()
      asked.clear()
      early.clear()
      holders.clear()
    },
  }
}

// An action in a line of the page's list.
export function summaryOf({ id, kind, label, time, last, count, asks }) {
  const inServer = asks.reduce((sum, one) => sum + (one.inServer || 0), 0)
  return { id, kind, label, time, took: last - time, client: count, server: inServer, questions: asks.length }
}
