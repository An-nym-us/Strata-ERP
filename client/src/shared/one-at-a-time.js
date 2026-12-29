// For a press that asks the server: a second one while the first is not through does nothing. Gives the asynchronous `work` as
// such a function; `busy`, a ref where one is given, says it on the screen.
export function oneAtATime(work, busy = { value: false }) {
  const show = (on) => {
    busy.value = on
  }
  return async (...given) => {
    if (busy.value) {
      return undefined
    }
    show(true)
    try {
      return await work(...given)
    } finally {
      show(false)
    }
  }
}
