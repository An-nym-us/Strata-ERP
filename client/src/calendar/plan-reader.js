// What a Gantt chart asks the server to work out what is late and what that pushes back (plan.js): the late records of the
// search, also those of another time than is shown, everything that waits for them in turn, and when each project ends. The
// server gives what the person may see: where something hidden hangs on a record, the answer simply does not have it.
import { computed, shallowReactive, watch } from 'vue'

import { api } from '../server/api.js'
import { valueOfFace } from '../server/moments.js'
import { and, or } from '../shared/domain.js'
import { untilGiven } from '../shared/in-turn.js'
import { attempt, offerUndo } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { changeOf } from './changes.js'
import { MOST, timesOf } from './timeline.js'
import { chainTo, endsAfter, forecast, isDone, knowsDone, nodeOf, troubleOf } from './plan.js'

const MOST_LINKED = 5000 // records read to follow who waits for whom; past that nothing is worked out, and that is said

// Fills `nodes` (id -> node, plan.js) with all that waits for `ids` in turn and what each of those waits for itself. `read`
// gives the records of a list of ids. `now`: also follows back what holds up, and on from every one found late; without it
// only what is needed to move `ids`. A record the server does not give is noted as null and not asked for again.
export async function readLinked(nodes, ids, read, parts, now = null) {
  const onward = new Set(ids) // those whose followers matter
  const seen = new Set()
  const fetch = async (missing) => {
    missing.forEach((id) => nodes.set(id, null))
    if (missing.length) {
      (await read(missing)).forEach((record) => nodes.set(record.id, nodeOf(record, parts)))
    }
  }
  await fetch(ids.filter((id) => !nodes.has(id))) // one that left the time the chart shows
  let front = [...ids]
  await untilGiven(async () => {
    front.forEach((id) => seen.add(id))
    const here = front.map((id) => nodes.get(id)).filter((node) => node && !node.done && node.start !== null)
    if (now !== null) {
      here.filter((node) => node.stop < now).forEach((node) => onward.add(node.id))
    }
    const follow = here.filter((node) => onward.has(node.id)).flatMap((node) => node.next)
    const again = follow.filter((id) => !onward.has(id) && seen.has(id)) // met as something that holds up, and now moved too
    follow.forEach((id) => onward.add(id))
    const back = here.filter((node) => now !== null || onward.has(node.id)).flatMap((node) => node.before)
    const met = [...new Set([...follow, ...back])].filter((id) => !seen.has(id))
    const missing = met.filter((id) => !nodes.has(id))
    if (nodes.size + missing.length > MOST_LINKED) {
      throw new Error(t('More than {0} records wait for each other here: too many to work out what moves along.', MOST_LINKED))
    }
    front = [...met, ...new Set(again)]
    await fetch(missing)
    return front.length === 0
  })
  return nodes
}

// The records of these ids, as the chart reads its own.
// asked once: to work out one move, or beside a question that is live and asks this again whenever its answer changes
export const readerOf = ({ model, names }) => async (ids) => (await api.model(model, 'search', { domain: [['id', 'in', ids]], fields: names.value, limit: 0 })).records

// What is late and what it does, read again whenever the chart's records are. `times` is what useTimes gives. Gives
// { plan, ghosts, ends, trouble, wholeOf, accept, behindDomain, toggleChain }.
export function usePlan(times) {
  const { data, model, names, parts, search } = times
  const read = readerOf(times)
  // nodes: what was read of who waits for whom; moves: where the forecast puts what is late and what waits for it; behind: how
  // many are; many: too many to follow; failed: why it could not be worked out, '' when it was; wholes: id -> { id, name, stop, first }, the ends of the projects on screen;
  // hidden: the person said "Not now"; chain: the ids of the chain that decides the end of the whole `chained`.
  const plan = shallowReactive({ nodes: new Map(), moves: new Map(), behind: [], many: false, failed: '', wholes: new Map(), hidden: false, chain: new Set(), chained: 0 })
  const wholeOf = (record) => (parts.whole && record[parts.whole] ? record[parts.whole].id || record[parts.whole] : 0)

  // Not done and past its end, or begun by now while it waits for something.
  function lateDomain() {
    const now = valueOfFace(data.now, parts.type)
    const open = parts.done ? [[parts.done, '=', false]] : []
    const waits = parts.before && parts.after ? [[parts.start, '<', now], [parts.before, '!=', false]] : []
    return and(search.domain(), open, [[parts.start, '!=', false]], or([[parts.stop, '<', now]], waits))
  }
  async function readLate(ask) {
    const shown = data.events.map((event) => [event.id, nodeOf(event.record, parts)])
    const none = { nodes: new Map(shown), moves: new Map(), behind: [], many: false, failed: '' }
    if (!knowsDone(parts)) {
      return none
    }
    let behind = [] // those past their end: that much is known also where what they push back is not
    try {
      const got = (await ask(model, 'search', { domain: lateDomain(), fields: names.value, limit: MOST + 1, order: `${parts.stop}, id` })).records.map((record) => nodeOf(record, parts))
      const open = got.filter((node) => !node.done)
      behind = open.filter((node) => node.stop < data.now).map((node) => node.id)
      if (got.length > MOST) {
        return { ...none, behind, many: true }
      }
      const nodes = await readLinked(new Map([...shown, ...got.map((node) => [node.id, node])]), open.map((node) => node.id), read, parts, data.now)
      const moves = forecast(nodes, data.now)
      return { ...none, nodes, moves, behind: open.filter((node) => moves.has(node.id) && node.start < data.now).map((node) => node.id) }
    } catch (problem) {
      return { ...none, behind, failed: problem.message }
    }
  }
  // When each project ends: the last end of its records that the person may see, now and by the first plan.
  async function readWholes(ask, { nodes, moves }) {
    const found = new Map()
    const records = [...data.events.map((event) => event.record), ...[...moves.keys()].map((id) => nodes.get(id).record)]
    const ids = [...new Set(records.map(wholeOf).filter(Boolean))]
    if (ids.length) {
      const { groups } = await ask(model, 'read_group', { domain: [[parts.whole, 'in', ids]], groupby: [parts.whole], aggregates: [`${parts.stop}:max`, ...(parts.firstStop ? [`${parts.firstStop}:max`] : [])] })
      const endOf = (value) => (value ? timesOf({ [parts.start]: value, [parts.stop]: value }, parts).stop : null)
      groups.filter(([, stop]) => stop).forEach(([[id, name], stop, first]) => found.set(id, { id, name, stop: endOf(stop), first: endOf(first) }))
    }
    return found
  }
  let asked = 0
  // What cannot be read is said in the strip and leaves nothing of the reading before: its moves are of another search.
  async function readAll() {
    asked += 1
    const mine = asked
    const { ask } = search.live
    const late = await readLate(ask)
    const wholes = await readWholes(ask, late).catch((problem) => {
      late.failed ||= problem.message
      return new Map()
    })
    if (mine === asked) {
      Object.assign(plan, late, { wholes, chain: new Set(), chained: 0 })
    }
  }
  // With every reading of the chart. When the clock goes past the end or the start of one on screen the chart is read again
  // whole, so that the questions of before are followed no longer (live.js).
  watch(() => data.events, readAll)
  watch(() => data.now, (now, before) => {
    if (data.events.some(({ start, stop }) => [start, stop].some((time) => time >= before && time < now))) {
      times.load()
    }
  })

  const ghosts = computed(() => (plan.hidden ? new Map() : plan.moves))
  const ends = computed(() => endsAfter(plan.wholes, plan.nodes, plan.moves, (node) => wholeOf(node.record)))
  const trouble = (event) => (knowsDone(parts) && !isDone(event.record, parts) ? troubleOf(event, plan.moves.get(event.id), data.now) : null)

  // Saves the forecast: every moved record or none of them, with one Undo for all.
  async function accept() {
    const changes = [...plan.moves.values()].map((move) => changeOf(times, plan.nodes.get(move.id), move))
    const back = await times.put(changes)
    if (back) {
      offerUndo(changes.length === 1 ? t('1 moved') : t('{0} moved', changes.length), back)
    }
  }
  // The list of what is behind, each by its number; when they are too many to know them all, by what they have in common.
  const behindDomain = () => (plan.many ? lateDomain() : [['id', 'in', plan.behind]])
  // Marks the chain of records that decides when a whole ends, or takes the marks off again.
  const toggleChain = (whole) =>
    attempt(async () => {
      if (plan.chained === whole) {
        return Object.assign(plan, { chain: new Set(), chained: 0 })
      }
      // asked once: a press on the end of a project
      const { records } = await api.model(model, 'search', { domain: [[parts.whole, '=', whole], [parts.stop, '!=', false], [parts.start, '!=', false]], fields: names.value, limit: 1, order: `${parts.stop} desc, id` })
      const nodes = new Map([...plan.nodes].filter(([, node]) => node))
      records.forEach((record) => nodes.set(record.id, nodeOf(record, parts)))
      let chain = []
      await untilGiven(async () => {
        if (records.length === 0 || nodes.size >= MOST_LINKED) {
          return true
        }
        chain = chainTo(nodes, records[0].id)
        const missing = chain.flatMap((id) => nodes.get(id).before).filter((id) => !nodes.has(id))
        missing.forEach((id) => nodes.set(id, null))
        if (missing.length) {
          (await read(missing)).forEach((record) => nodes.set(record.id, nodeOf(record, parts)))
        }
        return missing.length === 0
      })
      return Object.assign(plan, { chain: new Set(chain), chained: whole })
    })
  return { plan, ghosts, ends, trouble, wholeOf, accept, behindDomain, toggleChain }
}
