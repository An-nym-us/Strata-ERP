// The line to a browser over its debugging protocol: two pipes, each message ended by a zero, and not its WebSocket. That one packs
// every message, and Node unpacks them one by one with the help of other threads: on a full computer it took in 11 in a second.
// Dozens of open pages say more than that of what they ask the server, so an answer lay behind minutes of old messages, and the
// walk gave up on a browser that was well (2026-12-24). A pipe gives all that waits at once, and nobody else on the computer can
// speak to the browser.

// Gives { ask, forget, listen }: ask(method, params, sessionId) sends a question and gives its number and its answer, a
// promise; forget(number) no longer waits for one; what is no answer goes to all who listen. A browser that ended answers nothing
// any more, and one lost answer would hold the whole walk for ever: whoever waits then is told, and so is who asks later.
export function openLine(toBrowser, fromBrowser) {
  const open = new Map()
  const listeners = []
  let last = 0
  let isGone = false
  const hear = (said) => {
    if (!said.id) {
      listeners.forEach((listen) => listen(said))
      return
    }
    const { done, fail } = open.get(said.id) || {} // none: it is no longer waited for
    open.delete(said.id)
    if (said.error) {
      fail?.(new Error(said.error.message))
    } else {
      done?.(said.result)
    }
  }
  let begun = '' // of a message whose end is still to come
  fromBrowser.setEncoding('utf8').on('data', (text) => {
    const pieces = (begun + text).split('\0')
    begun = pieces.pop()
    pieces.forEach((one) => hear(JSON.parse(one)))
  })
  const gone = () => {
    isGone = true
    const waiting = [...open.values()]
    open.clear()
    waiting.forEach(({ fail }) => fail(new Error('the browser is gone')))
  }
  fromBrowser.on('close', gone)
  toBrowser.on('error', gone)
  const ask = (method, params, sessionId) => {
    last += 1
    const number = last
    const answer = new Promise((done, fail) => {
      if (isGone) {
        fail(new Error('the browser is gone'))
        return
      }
      open.set(number, { done, fail })
      toBrowser.write(`${JSON.stringify({ id: number, method, params, sessionId })}\0`)
    })
    return { number, answer }
  }
  return { ask, forget: (number) => open.delete(number), listen: (listener) => listeners.push(listener) }
}
