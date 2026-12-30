// What a person asks for on a screen, one wish after the other: each is taken into the draft once the server has drawn the screen
// with it, and what is done next goes on from it before that.
import { shallowRef } from 'vue'

import { notify } from '@client/shared/store.js'

// `draw(changes)`: a promise that the server has drawn the screen with these; `take(changes, key)`: puts them in the draft.
export function wishes(draw, take) {
  // The newest wish that is not taken over yet: { wanted: the changes with it, as homes, changes: the same as written, key, before:
  // the one it went on from, isDrawn, isRefused }.
  const asked = shallowRef(null)
  let answered = Promise.resolve()
  const takeOver = ({ changes, key }) => {
    asked.value = null
    take(changes, key)
  }
  // A wish that cannot be done is said and goes alone: those it went on from stay.
  const refuse = (mine, problem) => {
    mine.isRefused = true
    if (asked.value === mine) {
      notify(problem.message)
      let left = mine.before
      while (left && left.isRefused) {
        left = left.before
      }
      asked.value = left
      if (left && left.isDrawn) {
        takeOver(left)
      }
    }
    return false
  }
  // The server drew the screen with a wish: it is taken over unless more was asked for meanwhile, which holds it too.
  const accept = (mine) => {
    mine.isDrawn = true
    if (asked.value === mine) {
      takeOver(mine)
    }
    return true
  }
  return {
    // The newest list as homes, whether it is drawn yet or not; null when nothing is on its way.
    wanted: () => (asked.value ? asked.value.wanted : null),
    // A promise that all are answered: false where the last one was refused. The same one until more is asked for.
    settled: () => answered,
    forget() {
      asked.value = null
    },
    add(wanted, changes, key) {
      const mine = { wanted, changes, key, before: asked.value, isDrawn: false, isRefused: false }
      asked.value = mine
      const done = draw(changes).then(
        () => accept(mine),
        (problem) => refuse(mine, problem),
      )
      answered = answered.then(() => done)
      return answered
    },
  }
}
