// Fields that point at other records: one (many2one) or several shown as tags
// (many2many). Records are found by typing: a few matches are asked for, never
// the whole table.
import { reactive, watch } from 'vue'

import { api } from '../server/api.js'
import { and } from './domain.js'
import { questions } from './newest.js'

const MATCHES = 8

// The list of matches under a box someone types in. `within`: the conditions the view gives the
// field (domain="[('project_id', '=', project_id)]"), as they stand for the record on screen. `least`: how many letters are
// typed before anything is looked for; with fewer `state.wants` says that number, and nothing is found.
export function useMatches(model, exclude, within = () => [], least = () => 0) {
  const state = reactive({ open: false, typed: '', found: [], at: 0, wants: 0 })
  let timer = null
  let hiding = null
  const asked = questions()
  // Another kind of record is linked to by now: a match found, or still asked for, of the kind before would be linked under its name.
  watch(model, () => {
    asked.leave()
    state.found = []
  }, { flush: 'sync' })
  const ask = () => {
    clearTimeout(timer)
    state.wants = [...state.typed.trim()].length < least() ? least() : 0
    if (state.wants) {
      asked.leave()
      state.found = []
      return
    }
    timer = setTimeout(async () => {
      const isWanted = asked.begin()
      const show = (seen) => isWanted() && Object.assign(state, seen)
      try {
        const ids = exclude()
        const got = await api.model(model(), 'name_search', { name: state.typed, limit: MATCHES, domain: and(within(), ids.length ? [['id', 'not in', ids]] : []) }, false, asked.signal())
        show({ found: got.result, at: 0 })
      } catch {
        show({ found: [] })
      }
    }, 150)
  }
  const show = () => {
    clearTimeout(hiding)
    state.open = true
    ask()
  }
  const hide = () => {
    clearTimeout(hiding)
    hiding = setTimeout(() => (state.open = false), 150) // after a click on a match has landed
  }
  const move = (by) => (state.at = Math.max(0, Math.min(state.found.length - 1, state.at + by)))
  // Enter takes the match the mark is on, Escape closes the list; with no list open both are for what the box stands in.
  const enter = (event, pick) => {
    event.preventDefault()
    if (state.open && state.found[state.at]) {
      event.stopPropagation()
      pick(state.found[state.at])
    }
  }
  const escape = (event) => {
    if (state.open) {
      event.stopPropagation()
      state.open = false
    }
  }
  return { state, ask, show, hide, move, enter, escape }
}
