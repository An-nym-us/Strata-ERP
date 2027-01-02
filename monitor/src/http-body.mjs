// Reads a request body up to a byte limit, counting actual bytes. The buffered body is returned as a Buffer only when it is
// within the limit. A body that is not whole after `milliseconds` is given up; `timers` ({ set, clear }) gives a test the
// time in its hand.
export const CLOCK_TIMERS = { set: setTimeout, clear: clearTimeout }

// What goes past the limit is read on to its end and thrown away, as long as the whole is no more than this many times the
// limit: a connection closed while its sender still writes is reset, and the sender may never see the answer that says why.
export const READ_ON = 16

const TOO_LARGE = { tooLarge: true, body: null }

export function readRequestBody(request, limitBytes, milliseconds, timers = CLOCK_TIMERS) {
  return new Promise((resolve, reject) => {
    const chunks = []
    let byteCount = 0
    const reading = {
      timer: null,
      // Ends the reading: `finish` (resolve or reject) is told `result`, and nothing more is listened to. Only an error can
      // come after that, and changes nothing: a promise keeps its first answer.
      end(finish, result) {
        timers.clear(reading.timer)
        request.off('data', reading.takeChunk)
        request.off('end', reading.takeWhole)
        request.off('aborted', reading.giveUp)
        finish(result)
      },
      takeChunk(chunk) {
        byteCount += chunk.length
        if (byteCount <= limitBytes) {
          chunks.push(chunk)
          return
        }
        chunks.length = 0
        if (byteCount > limitBytes * READ_ON) {
          request.pause()
          reading.end(resolve, TOO_LARGE)
        }
      },
      takeWhole: () => reading.end(resolve, byteCount > limitBytes ? TOO_LARGE : { body: Buffer.concat(chunks, byteCount) }),
      giveUp: () => reading.end(resolve, { aborted: true, body: null }),
    }
    // Keep an error listener after the end too: a paused request may later emit while its response closes.
    request.on('error', (error) => reading.end(reject, error))
    request.on('data', reading.takeChunk)
    request.on('end', reading.takeWhole)
    request.on('aborted', reading.giveUp)
    reading.timer = timers.set(() => {
      request.pause() // untested (always so): the connection ends with the answer, whether the rest is read or not
      reading.end(resolve, byteCount > limitBytes ? TOO_LARGE : { tooLate: true, body: null })
    }, milliseconds)
  })
}
