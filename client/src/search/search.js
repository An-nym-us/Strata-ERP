// What every view of an action shares: the search box, the filters, the grouping, and which view
// is open. All of it lives in the address, so the browser's back, a breadcrumb and a copied
// address find the records as they were left, in whichever view.
import { computed, inject, provide, reactive, watch } from 'vue'
import { useRoute, useRouter } from 'vue-router'

import { and, dated, or } from '../shared/domain.js'
import { useLive } from '../server/live.js'
import { openKept } from '../shared/actions.js'
import { state } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { listOf, listQuery, listState, newWith, NOTHING, routeOf, sameAddress, sameQuery, trailOf, withRecord } from '../shared/trail.js'
import { groupingsFrom, keysOfKept, textOfGrouping } from './conditions.js'
import { dateDomain, dateSpans, dateWords, pressDate, startDates } from './dates.js'
import { offersOf, readWords, wordGroups } from './offers.js'
import { firstOf } from './saved.js'
import { AT_START, useTyping } from './typing.js'

// A list an address holds as JSON, of what `fits`. An address that was typed wrong says nothing.
const listIn = (text, fits = () => true) => {
  try {
    const said = JSON.parse(text || '[]')
    return Array.isArray(said) ? said.filter(fits) : []
  } catch {
    return []
  }
}
const isCustom = (one) => one && Array.isArray(one.domain) && typeof one.words === 'string'

const EMPTY = { filters: [], group: '', said: '', custom: '', order: '' }

// A search kept under a name as a screen shows it: its conditions as one custom filter with a star, its groupings and its order.
function stateOfSaved(saved, parts, fields) {
  return { filters: [], group: keysOfKept(saved.groups, parts.groups, fields), said: '', custom: JSON.stringify([{ domain: saved.domain, words: saved.name, star: saved.id }]), order: saved.order }
}

// The groupings a list's view asks for by default (default_group_by="stage_id, date:month"), as an address holds them.
function ownGroupOf(list, parts, fields) {
  const said = ((list && list.attrs.default_group_by) || '').split(',').map((one) => one.trim())
  return keysOfKept(said.filter((one) => Object.hasOwn(fields, one.split(':')[0])), parts.groups, fields)
}

// What an action starts with, from its context ({'search_default_mine': 1}, as in Odoo): filters, the options of a filter by a
// date, groupings in the order their numbers say, and words for a field ({'search_default_partner_id': 7}). A search the person
// chose to start with stands in place of all of it.
function startOf(action, parts, fields) {
  const saved = firstOf(state.searches[action.res_model], action.id)
  if (saved) {
    return stateOfSaved(saved, parts, fields)
  }
  const said = Object.entries(action.context || {}).filter(([key, value]) => key.startsWith('search_default_') && value).map(([key, value]) => [key.slice(15), value])
  const start = { ...EMPTY, filters: [] }
  const groups = []
  const words = []
  for (const [name, value] of said) {
    const dates = parts.dates.find((one) => one.name === name)
    if (parts.filters.some((filter) => filter.name === name)) {
      start.filters.push(name)
    } else if (dates) {
      start.filters.push(...startDates(value, dates.attrs.default_period).map((option) => `${name}~${option}`))
    } else if (parts.groups.some((group) => group.name === name)) {
      groups.push([Number(value) || 0, name])
    } else {
      words.push(Number.isInteger(value) ? { f: name, id: value } : { f: name, v: value })
    }
  }
  // As the view lists them, whatever order the context has.
  start.filters.sort((one, other) => parts.filters.findIndex((filter) => filter.name === one) - parts.filters.findIndex((filter) => filter.name === other))
  start.group = groups.sort(([one], [other]) => one - other).map(([, name]) => name).join(',')
  const fit = readWords(JSON.stringify(words), parts, fields)
  start.said = fit.length ? JSON.stringify(fit) : ''
  return start
}
const COMPARES = ['graph', 'pivot'] // the views that can set one time beside another
const NARROWED = ['list', 'kanban'] // those that show what is typed while one types
const isEmpty = (start) => !start.filters.length && !start.group && !start.said && !start.custom && !start.order

// Called once by a view's component, with its props ({ action, screens, trail, kind }). `follow(load, options)`, called once
// too, says what reads its records again (`load(true)`: quietly, where the screen stands); it asks with `live.ask` and follows
// what others save by that alone, with useLive's options (live.js). What it gives is also what <control-panel> inside it draws.
export function useSearch(props) {
  const live = useLive()
  let load = null // follow()
  let isBusy = () => false
  const follow = (reads, options) => {
    load = reads
    isBusy = (options && options.busy) || isBusy
    live.follow(reads, options)
  }
  const route = useRoute()
  const router = useRouter()
  const { action, screens } = props
  const { fields } = screens
  const parts = offersOf(screens, action.names)
  const start = startOf(action, parts, fields)
  // The grouping a list has before anybody chooses one (default_group_by="stage_id"), as the search keeps groupings. The address says
  // nothing of it, and NOTHING where the person took it off; the other views of the action know nothing of it. A board and a
  // Gantt chart read their own (kanban.js, timeline.js).
  const ownGroup = props.kind === 'list' ? ownGroupOf(screens.list, parts, fields) : ''
  const groupFrom = (said) => (said === NOTHING ? '' : said || ownGroup)
  // `isOwnGroup` of what is shown: nobody chose the grouping. The same one chosen is told, for the views that do not know it.
  const groupTold = ({ group, isOwnGroup }) => (group === ownGroup && (isOwnGroup || !group) ? '' : group || NOTHING)
  // Whether a search says nothing of its own, so that what the action starts with stands. One that was opened from a number
  // of a chart, or by a method that found some records, is about those: no search kept to start with is laid over it.
  const isBare = (said) => !said.filters.length && !said.text && !said.said && !said.group && !said.custom
  const read = (query) => {
    const said = listState(query)
    if (!isBare(said)) {
      return { ...said, group: groupFrom(said.group), isOwnGroup: !said.group, filters: said.filters.filter((name) => name !== NOTHING) }
    }
    // A search kept to start with stands whole, its groupings too, also where it has none.
    return said.within && start.custom ? { ...said, group: ownGroup, isOwnGroup: true } : { ...said, ...start, group: start.custom ? start.group : start.group || ownGroup, isOwnGroup: !start.custom && !start.group, filters: [...start.filters], order: said.order || start.order }
  }
  const view = reactive(read(route.query))
  // Something else is looked for: what is still on its way for the search before is not waited for.
  const loadAnew = () => {
    if (NARROWED.includes(props.kind)) {
      live.overtake()
    }
    load()
  }
  const typed = reactive({ text: '', panel: false })
  const typing = useTyping({ parts, view, load: loadAnew, isBusy: () => isBusy() })
  watch(() => typed.text, (text) => NARROWED.includes(props.kind) && typing.listen(text))
  const written = (shown = typing.told()) => {
    const told = { ...shown, group: groupTold(shown) }
    return listQuery(route.query, isBare(told) && !isEmpty(start) ? { ...told, filters: [NOTHING] } : told)
  }
  // Puts it in the address as a step of its own, so that back leads through each search, filter
  // and page ('replace' when the address held something that is not there).
  // Not once the person has gone on to a record or another action: a view that is still there a moment longer, or a
  // timer of it, never takes them back. Nor while the address has changed and the router has not taken it in yet: a
  // replace then cancels where they were going (the scroll timer of a list did, in the screen walk).
  const keep = (how = 'push') => {
    const now = trailOf(route)
    const going = !sameAddress(window.location.hash.slice(1), router.currentRoute.value.fullPath)
    if (!now || now.record || now.action !== props.trail.action || going) {
      return null
    }
    const query = written()
    return sameQuery(query, route.query) ? null : router[how](routeOf(withRecord(props.trail, ''), query))
  }
  const changed = () => {
    typing.startAgain()
    Object.assign(view, AT_START)
    keep()
    loadAnew()
  }

  // The part of a chart or a pivot table that was opened.
  const within = computed(() => listIn(view.within))
  const customFilters = computed(() => listIn(view.custom, isCustom)) // the custom filters added (conditions.js), and a kept search in use
  // Every word looked for: the one looked for in all text fields, and those of one field each.
  const words = computed(() => [...(view.text.trim() ? [{ f: '', v: view.text.trim() }] : []), ...readWords(view.said, parts, fields)])
  const groupsWith = (more) => wordGroups([...words.value, ...more], parts, fields, action.names)
  const wanted = computed(() => groupsWith([]))
  // The filters that are on, those of one set together: [{ set, filters }], any of a set being enough.
  const filterSets = computed(() => {
    const sets = new Map()
    for (const filter of parts.filters.filter((one) => view.filters.includes(one.name))) {
      sets.set(filter.set, [...(sets.get(filter.set) || []), filter])
    }
    return [...sets].map(([set, filters]) => ({ set, filters, domain: or(...filters.map((filter) => filter.domain)) }))
  })
  // The filters by a date that are on, with what is ticked of each: [{ filter, chosen }].
  const chosenOf = (name) => view.filters.filter((one) => one.startsWith(`${name}~`)).map((one) => one.slice(name.length + 1))
  const dateFilters = computed(() => parts.dates.map((filter) => ({ filter, chosen: chosenOf(filter.name) })).filter((one) => dateDomain(one.filter.field, one.chosen).length))
  // What a chart or a pivot table is set beside: { filter, chosen, how }, the first filter by a date that is on. Null for none.
  const beside = computed(() => {
    const [first] = dateFilters.value
    return first && ['previous', 'year'].includes(view.compare) ? { ...first, how: view.compare } : null
  })

  const canCompare = COMPARES.includes(props.kind)
  const comparing = computed(() => canCompare && Boolean(beside.value))

  // What the person searches for: the filters, the custom ones and the words typed; not the action's own conditions. `then`: with the
  // time that is compared with in place of the one ticked; `more`: words looked for besides, those only typed.
  const searchedFor = (then = false, more = []) => {
    const dates = dateFilters.value.map(({ filter, chosen }) => dateDomain(filter.field, chosen, then && beside.value && beside.value.filter === filter ? beside.value.how : ''))
    return and(...filterSets.value.map((one) => one.domain), ...dates, ...customFilters.value.map((one) => one.domain), ...groupsWith(more).map((one) => one.domain))
  }
  const domain = (then = false) => dated(and(action.domain || [], searchedFor(then, typing.words()), within.value), fields)
  // The two times of a comparison, for a chart and a pivot table: what each is called, its conditions and its days (dates.js). Null without one.
  const compared = () => {
    if (!beside.value) {
      return null
    }
    const { filter, chosen, how } = beside.value
    return { field: filter.field, now: { label: dateWords(chosen), domain: domain(), spans: dateSpans(chosen) }, then: { label: dateWords(chosen, how), domain: domain(true), spans: dateSpans(chosen, how) } }
  }

  // ---- changing it --------------------------------------------------------------------------

  const setCustom = (list) => (view.custom = list.length ? JSON.stringify(list) : '')
  // A custom filter; in place of another, or of the filters of a facet, where one was changed (`instead` takes those away).
  const addCustom = (filter, instead = null) => {
    if (instead) {
      instead()
    }
    setCustom([...customFilters.value, { domain: filter.domain, words: filter.words }])
    changed()
  }
  const without = (names) => (view.filters = view.filters.filter((one) => !names.includes(one)))
  // A search kept under a name takes the place of all that stood; pressed again it is gone, with what it brought.
  const isUsed = (saved) => customFilters.value.some((one) => one.star === saved.id)
  const dropSaved = (id) => {
    const saved = (state.searches[action.res_model] || []).find((one) => one.id === id)
    if (saved && view.group === stateOfSaved(saved, parts, fields).group) {
      Object.assign(view, { group: ownGroup, isOwnGroup: true })
    }
    if (saved && view.order === saved.order) {
      view.order = ''
    }
    setCustom(customFilters.value.filter((one) => one.star !== id))
  }
  const useSaved = (saved) => {
    if (isUsed(saved)) {
      dropSaved(saved.id)
    } else {
      Object.assign(view, { text: '', compare: '', isOwnGroup: false, ...stateOfSaved(saved, parts, fields) })
    }
    changed()
  }
  const toggleFilter = (name) => {
    view.filters = view.filters.includes(name) ? view.filters.filter((one) => one !== name) : [...view.filters, name]
    changed()
  }
  const toggleDate = (name, option) => {
    const chosen = pressDate(chosenOf(name), option)
    view.filters = [...view.filters.filter((one) => !one.startsWith(`${name}~`)), ...chosen.map((one) => `${name}~${one}`)]
    changed()
  }
  const compareWith = (how) => {
    view.compare = view.compare === how ? '' : how
    changed()
  }
  const addWord = (word) => {
    const same = words.value.some((one) => one.f === word.f && one.v === word.v && one.id === word.id)
    if (word.f === '' && !view.text.trim()) {
      view.text = word.v
    } else if (!same) {
      view.said = JSON.stringify([...readWords(view.said, parts, fields), word])
    }
    typing.forget()
    typed.text = ''
    changed()
  }
  const dropWords = (name) => {
    const left = readWords(view.said, parts, fields).filter((one) => one.f !== name)
    view.said = left.length ? JSON.stringify(left) : ''
    view.text = name === '' ? '' : view.text
  }

  // The groupings chosen, in their order: the view's own ways ('stage', 'date:week') and those of a field ('field:partner_id').
  const groupings = computed(() => groupingsFrom(view.group, parts.groups, fields))
  const grouping = computed(() => groupings.value[0] || null) // the first, which is what a board's columns and a Gantt chart's rows are
  const groupBy = (name) => {
    Object.assign(view, { group: name, isOwnGroup: false })
    changed()
  }
  // One more grouping, or one fewer; `name` with the part of a date it is by.
  const toggleGroup = (name) => {
    const [wantedOne] = groupingsFrom(name, parts.groups, fields)
    if (wantedOne) {
      const same = (one) => textOfGrouping(one) === textOfGrouping(wantedOne)
      const left = groupings.value.filter((one) => !same(one))
      groupBy((left.length < groupings.value.length ? left : [...left, wantedOne]).map((one) => one.key).join(','))
    }
  }
  // What is on, as the search bar shows it: [{ key, kind, label, words, domain, drop }], and `star` for a kept search.
  const facets = computed(() => {
    const facet = (key, kind, label, said, take, more = {}) => {
      const drop = () => {
        take()
        changed()
      }
      return { key, kind, label, words: said, drop, take, ...more }
    }
    return [
      ...wanted.value.map((one) => facet(`w${one.f}`, 'words', one.label, one.words, () => dropWords(one.f), { domain: one.domain })),
      ...filterSets.value.map((one) => facet(`f${one.set}`, 'filter', '', one.filters.map((filter) => filter.label), () => without(one.filters.map((filter) => filter.name)), { domain: one.domain })),
      ...dateFilters.value.map(({ filter, chosen }) => facet(`d${filter.name}`, 'date', filter.label, [dateWords(chosen)], () => without(chosen.map((option) => `${filter.name}~${option}`)), { domain: dateDomain(filter.field, chosen) })),
      ...(comparing.value ? [facet('j', 'compare', t('Comparison'), [dateWords(beside.value.chosen, beside.value.how)], () => (view.compare = ''))] : []),
      ...customFilters.value.map((one, at) => facet(`c${at}`, one.star ? 'star' : 'custom', '', [one.words], () => (one.star ? dropSaved(one.star) : setCustom(customFilters.value.filter((_, index) => index !== at))), { domain: one.domain })),
      ...(groupings.value.length ? [facet('g', 'group', '', groupings.value.map((one) => one.label), () => (view.group = ''))] : []),
      ...(view.within ? [facet('i', 'within', '', [view.withinName], () => Object.assign(view, { within: '', withinName: '' }))] : []),
    ]
  })
  const orderBy = (order) => {
    view.order = order
    changed()
  }
  // What is kept of it under a name (saved.js).
  const toKeep = () => ({ domain: searchedFor(), groups: groupings.value.map(textOfGrouping), order: view.order })
  // The other views of the action, opened on the same records.
  const switchTo = (kind) => {
    if (kind === props.kind) {
      return
    }
    typing.forget()
    Object.assign(view, { ...AT_START, kind })
    keep()
  }
  // A list of the records behind a bar or a cell: these conditions are added to what is asked for already. `then`: a bar of the
  // time compared with, whose days are asked for in place of those ticked.
  const openWithin = (conditions, name, then = false) => {
    const { filter, chosen, how } = (then && beside.value) || { chosen: [] }
    const days = filter ? dateDomain(filter.field, chosen, how) : []
    const filters = view.filters.filter((one) => !filter || !one.startsWith(`${filter.name}~`))
    const behind = { within: JSON.stringify(and(within.value, days, conditions)), withinName: [view.withinName, name].filter(Boolean).join(' / ') }
    return router.push(routeOf(withRecord(props.trail, ''), written({ ...view, ...behind, filters, compare: '', kind: 'list', group: '', ...AT_START })))
  }
  // `around`: the ids of the records the view shows, in its order, for the form's "previous" and "next".
  const open = (record, around = []) => {
    state.around = { list: listOf(props.trail), ids: around }
    return router.push(routeOf(withRecord(props.trail, record), written()))
  }
  // A new record that starts with these values: the day pressed on a calendar, the column of a board. `typed`: the fields of them the person typed.
  const openNew = (values, typedFields = []) => router.push(newWith(props.trail, values, written(), typedFields))
  // What an action is told of this screen when it is opened from the record `id`, 0 for several (actions.js).
  const opening = (id, reload) => ({ trail: props.trail, id, query: written(), reload })
  const openFrom = (id, target) => openKept(target, opening(id))

  // The address changed under the view (the menu clicked again, back to an earlier search): show what it says now. Not when
  // it leads to another action: this view is still there while that one's comes, nor when it says what the view would write
  // itself (the place a list was scrolled to, written by keep).
  const shownAction = props.trail.action
  watch(
    () => route.fullPath,
    () => {
      const now = trailOf(route)
      const said = read(route.query)
      if (now && !now.record && now.action === shownAction && (said.kind || action.kinds[0]) === props.kind && !sameQuery(written(), route.query)) {
        typing.forget()
        Object.assign(view, said)
        typed.text = ''
        loadAnew()
      }
    },
  )
  const search = {
    live, follow, action, screens, fields, parts, view, typed, typing, reload: () => load(), kinds: action.kinds, kind: props.kind, keep, domain, toKeep, compared, canCompare, comparing, facets, groupings, grouping,
    addCustom, useSaved, isUsed, toggleFilter, toggleDate, chosenOf, dateFilters, compareWith, addWord, toggleGroup, orderBy, switchTo, open, openNew, opening, openFrom, openWithin,
  }
  provide('search', search)
  return search
}

// For <control-panel>: the search of the view it stands in.
export const theSearch = () => inject('search')
