// The rows of a list of its own put in order by dragging them (RowGrip.vue): they change places in what the list holds of its
// search, and the server gives them their numbers.
import { api } from '../server/api.js'
import { attempt } from '../shared/store.js'

// stretch(): the records the list holds (longlist.js); number: the field their order is kept in; reload(): reads them again.
export function useRowOrder({ stretch, model, number, reload }) {
  let before = null // { of, loaded, ids, moved, from, to }: how it stood when a row was picked up, and between which places it went since
  const placeOf = (of, record) => [...of.loaded.keys()].find((at) => of.loaded.get(at)?.id === record.id)

  // Puts a record `steps` places down, or up; past what is held of the search it stays where it is.
  const move = (record, steps) => {
    const of = stretch()
    const from = placeOf(of, record)
    const way = Math.sign(steps)
    let at = from
    while (at !== from + steps && of.loaded.get(at + way)) {
      before ||= { of, loaded: new Map(of.loaded), ids: of.ids && [...of.ids], moved: record.id, from, to: from }
      const other = of.loaded.get(at + way)
      of.loaded.set(at + way, of.loaded.get(at))
      of.loaded.set(at, other)
      if (of.ids) {
        [of.ids[at], of.ids[at + way]] = [of.ids[at + way], of.ids[at]]
      }
      at += way
      before.from = Math.min(before.from, at)
      before.to = Math.max(before.to, at)
    }
  }

  const back = () => {
    if (before) {
      const { of, loaded, ids } = before
      loaded.forEach((record, at) => of.loaded.set(at, record))
      ids?.forEach((id, at) => (of.ids[at] = id))
    }
    before = null
  }

  // The rows it went past, and the one below them, are told to the server in their new order.
  const keep = async () => {
    if (!before) {
      return
    }
    const { of, moved, from, to } = before
    before = null
    const ids = []
    for (let at = from; at <= to + 1; at += 1) {
      const record = of.loaded.get(at)
      if (record && !record.gone) {
        ids.push(record.id)
      }
    }
    await attempt(() => api.model(model, 'resequence', { ids, field: number, moved: { id: moved, values: {} } }))
    await reload() // refused or not, the list shows what is kept
  }
  return { move, back, keep }
}
