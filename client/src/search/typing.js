// What is only typed in the search field narrows the records while one types: a moment after the last letter the view asks for
// what Enter would ask for, and once the field is empty again it stands as it stood before. None of it goes into the address,
// a kept search or a chip: that is for what a person took from the lines under the field.
import { onBeforeUnmount, shallowRef } from 'vue'

import { suggestionsFor } from './offers.js'

export const PAUSE = 300 // milliseconds after the last letter
const LETTERS = 2 // fewer say too little to look for; one digit is a number already

// Where in its records a view stands: at the first one, and all of them.
export const AT_START = Object.freeze({ offset: 0, top: 0, end: false, range: '' })
const placeIn = ({ offset, top, end, range }) => ({ offset, top, end, range })

// The word looked for while `text` is typed, the one Enter takes: that of the first line offered. Null where that is too little.
export function wordTyped(parts, text) {
  const said = text.trim()
  const isEnough = [...said].length >= LETTERS || /^\d$/u.test(said)
  const [first] = isEnough ? suggestionsFor(parts, said) : []
  return first ? first.word : null
}

// `parts`: what the search offers (offers.js); `view`: what the screen shows (search.js); `load()` reads the records again;
// `isBusy()`: the person is in the middle of something that would be disturbed (a row being typed in).
export function useTyping({ parts, view, load, isBusy }) {
  const word = shallowRef(null) // what the records are narrowed by, besides what stands as chips
  let before = null // where the view stood without it
  let waiting = 0

  const hold = () => clearTimeout(waiting)
  // It counts no more, and whoever says so reads the records or leaves the screen.
  const forget = () => {
    hold()
    word.value = null
    before = null
  }
  const narrow = (next) => {
    if (JSON.stringify(next) === JSON.stringify(word.value)) {
      return
    }
    before ||= placeIn(view)
    Object.assign(view, next ? AT_START : before)
    word.value = next
    before = next ? before : null
    load()
  }
  const listen = (text) => {
    hold()
    if (!text.trim()) {
      narrow(null) // at once: there is nothing to wait for
      return
    }
    waiting = setTimeout(() => (isBusy() ? listen(text) : narrow(wordTyped(parts, text))), PAUSE)
  }
  onBeforeUnmount(hold)

  return {
    hold, forget, listen,
    words: () => (word.value ? [word.value] : []),
    // The view as the address may tell of it: where it stood before anything was typed.
    told: () => (before ? { ...view, ...before } : view),
    // Another filter or another order: the place of before is one of records that are not shown so any more.
    startAgain: () => (before &&= { ...AT_START }),
  }
}
