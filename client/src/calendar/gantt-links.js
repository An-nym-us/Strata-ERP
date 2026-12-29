// The links of a Gantt chart, drawn by hand: from a bar's dot to another bar, which then waits for it (or the other way
// from the dot at its start), and taken away by a press on the arrow.
import { ref } from 'vue'

import { api } from '../server/api.js'
import { dragFrom } from '../shared/drag.js'
import { attempt, offerUndo } from '../shared/store.js'
import { t } from '../shared/texts.js'

// `track`: the element the bars stand in; `warn(id, say, undo, said)` says what a new link breaks (bar-moves.js).
export function useLinks(times, { track, warn }) {
  const { data, fields, parts, may, model } = times
  const mayLink = Boolean(parts.before) && may.write && !fields[parts.before].readonly
  const line = ref(null) // the arrow being drawn: { path }
  const nameHere = (id) => (data.events.find((event) => event.id === id) || { record: {} }).record.name || `#${id}`
  const barUnder = (x, y) => {
    const element = document.elementsFromPoint(x, y).map((one) => one.closest('.gantt-bar')).find(Boolean)
    return element ? Number(element.dataset.id) : 0
  }

  async function link(from, to, how) {
    const write = (what) => api.model(model, 'write', { ids: [to], values: { [parts.before]: { [what]: [from] } } })
    const done = await attempt(() => write(how).then(() => true))
    await times.load()
    if (!done) {
      return
    }
    const undo = async () => {
      await write(how === 'add' ? 'remove' : 'add')
      await times.load()
    }
    const said = how === 'add' ? t('{0} now waits for {1}', nameHere(to), nameHere(from)) : t('{0} no longer waits for {1}', nameHere(to), nameHere(from))
    await warn(from, () => offerUndo(said, undo), undo, said)
  }

  // From a bar's dot at its end to what waits for it, or from the dot at its start to what it waits for.
  function drawLink(press, bar, y, atEnd) {
    const box = track.value.getBoundingClientRect()
    const x1 = atEnd ? bar.left + bar.width : bar.left
    dragFrom(press, {
      start: () => (data.open = null),
      move: (x, to) => (line.value = { path: `M${x1} ${y}L${x - box.left} ${to - box.top}` }),
      cancel: () => (line.value = null),
      drop: async (x, to) => {
        line.value = null
        const other = barUnder(x, to)
        if (other && other !== bar.event.id) {
          await link(atEnd ? bar.event.id : other, atEnd ? other : bar.event.id, 'add')
        }
      },
    })
  }
  return { mayLink, line, drawLink, link }
}
