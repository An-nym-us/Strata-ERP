// Reads one password line from a raw terminal or a pipe: cursor keys and Backspace edit the text, and split UTF-8 stays whole.
import { emitKeypressEvents } from 'node:readline'

// The characters of a line being typed and where its cursor stands.
function createTypedLine() {
  const characters = []
  let cursor = 0
  // What each key that writes nothing does.
  const moves = {
    backspace() {
      if (cursor > 0) {
        cursor -= 1
        characters.splice(cursor, 1)
      }
    },
    delete: () => characters.splice(cursor, 1),
    left() {
      cursor = Math.max(0, cursor - 1)
    },
    right() {
      cursor = Math.min(characters.length, cursor + 1)
    },
    home() {
      cursor = 0
    },
    end() {
      cursor = characters.length
    },
  }
  return {
    text: () => characters.join(''),
    press(text, key) {
      if (Object.hasOwn(moves, key.name ?? '')) {
        moves[key.name]()
      } else if (!key.ctrl && !key.meta && typeof text === 'string' && text.length && !/\p{Cc}/u.test(text)) {
        const added = Array.from(text)
        characters.splice(cursor, 0, ...added)
        cursor += added.length
      }
    },
  }
}

// Reads one hidden password line; resolves { text, cancelled }, where Ctrl+C cancels without changing the text.
export function readPasswordLine(stream) {
  return new Promise((resolvePromise) => {
    emitKeypressEvents(stream)
    const line = createTypedLine()
    const reading = {
      finish(result) {
        stream.off('keypress', reading.takeKey)
        stream.off('end', reading.takeEnd)
        resolvePromise(result)
      },
      takeEnd: () => reading.finish({ text: line.text(), cancelled: false }),
      takeKey(text, key = {}) {
        if (key.ctrl && key.name === 'c') {
          reading.finish({ text: '', cancelled: true })
        } else if (key.name === 'return' || key.name === 'enter') {
          reading.takeEnd()
        } else {
          line.press(text, key)
        }
      },
    }
    stream.on('keypress', reading.takeKey)
    stream.once('end', reading.takeEnd)
    stream.resume?.()
  })
}
