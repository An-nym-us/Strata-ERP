// Moving the bars of a Gantt chart, by dragging, by stretching an end and by the arrow keys, all by the same rules: what
// waits for the moved one slides along while it is moved, each keeping its gap (plan.js), nothing begins before what it
// waits for ends, and letting go saves all of it together, with one Undo. With the switch "Move what waits along" off only
// the one moves, and a move that breaks a link says so and offers to put it right.
import { computed, reactive, ref } from 'vue'

import { api, session } from '../server/api.js'
import { formatNumber } from '../server/moments.js'
import { dragFrom } from '../shared/drag.js'
import { attempt, offerUndo } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { DAY, pushedBy, snapAt, snapped, spanText } from './timeline.js'
import { changeOf } from './changes.js'
import { readLinked, readerOf } from './plan-reader.js'
import { carriedBy, earliestOf, nodeOf } from './plan.js'

const RESTS = 900 // how long after the last arrow key a moved bar is saved, in milliseconds

// `faceAt(x)`: the time under a place of the screen; `rowAt(y)`: the row there; `rowValues(from, to)`: what a record is
// given in another row; `scroller()`: the element whose edges scroll during a drag.
export function useBarMoves(times, { faceAt, rowAt, rowValues, scroller }) {
  const { data, parts, scale, movable } = times
  const read = readerOf(times)
  const moving = reactive(new Map()) // id -> { start, stop }: where bars stand while something is moved
  // The bar that is moved itself: `key` its own, `row` the row it is over, `text` what is said beside it.
  const drag = reactive({ id: 0, key: '', from: null, row: null, text: '' })
  const linked = Boolean(parts.before && parts.after)

  // ---- the switch, the person's own ------------------------------------------------------------
  const own = () => (session.user && session.user.settings) || {}
  const switched = ref(own().gantt_moves_waiting !== false)
  const along = computed(() => linked && switched.value)
  async function setAlong(on) {
    switched.value = on
    own().gantt_moves_waiting = on
    await attempt(() => api.model('res.users.settings', 'call/set_values', { args: [{ gantt_moves_waiting: on }] }))
  }

  // ---- one move, however it is made --------------------------------------------------------------
  const snapOf = (event) => (event.whole ? DAY : snapAt(parts, scale.value))
  // How a move changes the times, by how much: all of it, its end, or its start. One step is left of a bar, or all of one that
  // is shorter than that.
  const shapes = {
    all: (event, by) => ({ start: event.start + by, stop: event.stop + by }),
    end: (event, by) => ({ start: event.start, stop: Math.max(event.stop + by, Math.min(event.stop, event.start + snapOf(event))) }),
    start: (event, by) => ({ start: Math.min(event.start + by, Math.max(event.start, event.stop - snapOf(event))), stop: event.stop }),
  }
  function show(move) {
    const now = new Map([[move.event.id, move.to], ...move.carried.map((one) => [one.id, one])])
    ;[...moving.keys()].filter((id) => !now.has(id)).forEach((id) => moving.delete(id))
    now.forEach(({ start, stop }, id) => moving.set(id, { start, stop }))
    const said = [spanText({ ...move.to, whole: move.event.whole })]
    if (move.held) {
      said.push(t('not before what it waits for ends'))
    }
    if (move.carried.length) {
      said.push(move.carried.length === 1 ? t('1 moves along') : t('{0} move along', formatNumber(move.carried.length)))
    }
    drag.text = said.join(' · ')
  }
  function place(move, by) {
    const { event, how, nodes } = move
    move.by = by
    let to = shapes[how](event, by)
    const earliest = along.value ? earliestOf(nodes, event.id) : -Infinity
    move.held = how !== 'end' && to.start < earliest
    if (move.held) {
      to = shapes[how](event, earliest - event.start)
    }
    move.to = to
    move.carried = along.value ? carriedBy(nodes, event.id, to) : []
    if (drag.id === event.id) {
      show(move)
    }
    return true
  }
  // A move begun: { event, how, nodes, whole, to, carried, held }. `nodes` starts with what is on screen, so that bars slide
  // at once; `whole` ends when the rest was read.
  function begin(event, how) {
    const nodes = new Map(data.events.map((one) => [one.id, nodeOf(one.record, parts)]))
    const move = { event, how, by: 0, nodes, to: { start: event.start, stop: event.stop }, carried: [], held: false }
    move.whole = along.value ? attempt(() => readLinked(nodes, [event.id], read, parts).then(() => true)).then((done) => done && place(move, move.by)) : Promise.resolve(true)
    return move
  }
  const rest = () => {
    moving.clear()
    Object.assign(drag, { id: 0, key: '', from: null, row: null, text: '' })
  }

  // ---- with the switch off: a link that no longer holds ---------------------------------------------
  async function warn(id, say, undo, said) {
    if (!linked) {
      return say()
    }
    const nodes = await attempt(() => readLinked(new Map(data.events.map((event) => [event.id, nodeOf(event.record, parts)])), [id], read, parts))
    const moved = nodes && nodes.get(id)
    if (!moved || moved.start === null || moved.done) {
      return say()
    }
    const [late] = moved.before.map((one) => nodes.get(one)).filter((node) => node && !node.done && node.stop !== null && node.stop > moved.start).sort((one, other) => other.stop - one.stop)
    const save = (moves) => async () => {
      const back = await times.put(moves.map((move) => changeOf(times, nodes.get(move.id), move)))
      if (back) {
        offerUndo(t('{0} moved', formatNumber(moves.length)), async () => {
          await back()
          await undo()
        })
      }
    }
    const from = late ? { ...moved, start: late.stop, stop: moved.stop + late.stop - moved.start } : moved
    const pushed = pushedBy(new Map([...[...nodes].filter(([, node]) => node), [id, from]]), id)
    if (late) {
      return offerUndo(t('{0} It now begins before {1} ends.', `${said}.`, late.record.name), undo, { label: t('Put it after'), run: save([{ id, start: from.start, stop: from.stop }, ...pushed]) })
    }
    return pushed.length ? offerUndo(t('{0} Waiting for it, but now beginning too early: {1}.', `${said}.`, formatNumber(pushed.length)), undo, { label: t('Move them along'), run: save(pushed) }) : say()
  }

  // ---- how a move ends --------------------------------------------------------------------------
  // Saves a move. What waits is worked out once more, with all that was read meanwhile.
  async function finish(move, values = {}) {
    const known = await move.whole
    const { event, to } = move
    if (!known) {
      return rest() // what waits could not be read, and that was said: nothing is moved without it
    }
    if (to.start !== event.start || to.stop !== event.stop || Object.keys(values).length) {
      const said = t('Moved to {0}', spanText({ ...to, whole: event.whole }))
      if (along.value) {
        const changes = [changeOf(times, nodeOf(event.record, parts), to, values), ...move.carried.map((one) => changeOf(times, move.nodes.get(one.id), one))]
        const back = await times.put(changes)
        if (back) {
          offerUndo(move.carried.length ? t('{0}, with what waits for it: {1}', said, formatNumber(move.carried.length)) : said, back)
        }
      } else {
        await times.move(event, { ...to, whole: event.whole }, values, (back, say) => warn(event.id, say, back, said))
      }
    }
    return rest()
  }

  // ---- by the pointer -------------------------------------------------------------------------------
  // A press on a bar (`how` all) or on one of its ends (start, end); `bar` is the one drawn, in `row`.
  function pick(press, bar, row, how = 'all') {
    if (!movable || drag.id) {
      return
    }
    const from = faceAt(press.clientX)
    let move = null
    dragFrom(press, {
      start: () => {
        data.open = null
        move = begin(bar.event, how)
        Object.assign(drag, { id: bar.event.id, key: bar.key, from: row, row })
        show(move)
      },
      move: (x, y) => {
        drag.row = (how === 'all' && rowAt(y)) || drag.row
        place(move, snapped(faceAt(x) - from, snapOf(bar.event)))
      },
      scrollers: () => [scroller()],
      cancel: rest,
      drop: () => finish(move, rowValues(row, drag.row)),
    })
  }

  // ---- by the keys, and the buttons of a card ------------------------------------------------------
  let stepping = null // the move the keys are making, and the clock that saves it when they rest
  let timer = 0
  const settle = () => {
    clearTimeout(timer)
    const move = stepping
    stepping = null
    return move ? finish(move) : undefined
  }
  const giveUp = () => {
    clearTimeout(timer)
    stepping = null
    rest()
  }
  // One step later (1) or earlier (-1), as a drag at this scale would go.
  function step(event, by, how = 'all') {
    if (!movable || (drag.id && !(stepping && stepping.event.id === event.id && stepping.how === how))) {
      return
    }
    if (!stepping) {
      stepping = begin(event, how)
      Object.assign(drag, { id: event.id })
    }
    const now = how === 'end' ? stepping.to.stop - event.stop : stepping.to.start - event.start // where it stands, which may be where it was held
    place(stepping, now + (by * snapOf(event)))
    clearTimeout(timer)
    timer = setTimeout(settle, RESTS)
  }
  // The keys of a bar that has the focus: with Shift left and right move it, with Alt its end; alone they go through time, as
  // everywhere else. True when the key was one of them.
  function key(press, bar) {
    if (press.ctrlKey || press.metaKey) {
      return false
    }
    const by = { ArrowLeft: -1, ArrowRight: 1 }[press.key]
    if (by && movable && (press.shiftKey || press.altKey)) {
      step(bar.event, by, press.shiftKey ? 'all' : 'end')
      return true
    }
    if (stepping && press.key === 'Escape') {
      giveUp()
      return true
    }
    if (stepping && press.key === 'Enter') {
      settle()
      return true
    }
    return false
  }

  return { moving, drag, linked, along, setAlong, pick, step, key, settle, giveUp, warn, busy: () => Boolean(drag.id) }
}
