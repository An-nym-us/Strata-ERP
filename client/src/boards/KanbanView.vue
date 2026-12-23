<script>
// A model's records as cards on a board, drawn from its kanban view. Grouped, it has a column per
// group: cards are dragged between them and into a new order, columns fold, move, and are made and
// renamed by whoever may. A column loads more cards as one scrolls it, and a board one comes back
// to is as it was left. Not grouped, the cards fill the screen.
import { computed, nextTick, onBeforeUnmount, onMounted, provide, reactive, ref } from 'vue'

import { api } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { and, inGroup } from '../shared/domain.js'
import { device } from '../shared/device.js'
import { dragFrom } from '../shared/drag.js'
import { barOf, boardParts, columnsOf, keepBoard, keptBoard, PAGE, placeAt, takeProgress } from './kanban.js'
import { sameValue, toServer } from '../shared/format.js'
import { formatNumber } from '../server/moments.js'
import { reducedMotion, staggerOf } from '../shared/motion.js'
import { useSearch } from '../search/search.js'
import { attempt, loadViews, offerUndo, sure } from '../shared/store.js'
import { valuesAsShown } from '../shared/shown-values.js'
import { t } from '../shared/texts.js'
import { offered } from '../views/views.js'

export default {
  name: 'KanbanView',
  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },
  setup(props) {
    const { action, screens } = props
    const fields = screens.fields
    const model = action.res_model
    useDebugScreen({
      model,
      viewType: props.kind || 'kanban',
      viewId: screens.ids?.[props.kind || 'kanban'] || 0,
      actionId: Number(action.id) || 0,
      fields,
    })
    const parts = boardParts(screens.kanban, fields)
    const may = offered(screens.kanban, screens.may)
    const search = useSearch(props, (quiet) => (quiet ? refresh() : load()), {
      busy: () => Boolean(data.lifted || data.menu !== null || data.quick || data.naming || data.adding),
      records: () => data.columns.flatMap((column) => column.records),
    })
    const { ask, begin, state: live } = search.live
    const root = ref(null)
    const data = reactive({ columns: [], count: 0, ready: false, menu: null, quick: null, typed: '', naming: null, adding: false, lifted: 0 })
    const defaults = Object.fromEntries(Object.entries(action.context).filter(([key]) => key.startsWith('default_')))
    const boardElement = () => (root.value && root.value.$el) || root.value

    // What the columns are: the grouping chosen in the search panel, or the view's own.
    const group = computed(() => {
      const chosen = search.grouping.value
      const [name, part = ''] = chosen ? [chosen.field, chosen.by] : parts.groupBy.split(':')
      return Object.hasOwn(fields, name) ? { field: fields[name], name, by: ['date', 'datetime'].includes(fields[name].type) ? part || 'month' : '' } : null
    })
    const linked = computed(() => (group.value && group.value.field.type === 'many2one' ? group.value.field : null))
    const movable = computed(() => Boolean(group.value) && may.write && parts.draggable && !group.value.by && !group.value.field.readonly && group.value.field.type !== 'many2many')
    const ordered = Object.hasOwn(fields, 'sequence') && fields.sequence.type === 'integer' && !fields.sequence.readonly
    // A new place within a column is kept only by a model with a writable whole-number sequence and a
    // view not sorted by another order (which would take no dragged order anyway).
    const reorderable = computed(() => ordered && !search.view.order)
    const stages = ref({}) // what the person may do with the columns themselves, when they are records

    // On a phone a column fills the board: the arrows step through them and a swipe snaps to one.
    const facing = ref(0) // the index of the column in sight
    const columnInSight = computed(() => Math.min(facing.value, Math.max(0, data.columns.length - 1)))
    const canSlide = computed(() => device.phone && Boolean(group.value) && data.columns.length > 1)
    const noteColumn = () => {
      const board = boardElement()
      const columns = board ? [...board.querySelectorAll('.column')] : []
      if (!columns.length) {
        return
      }
      let at = 0
      columns.forEach((column, index) => {
        if (Math.abs(column.offsetLeft - board.scrollLeft) < Math.abs(columns[at].offsetLeft - board.scrollLeft)) {
          at = index
        }
      })
      facing.value = at
    }
    const slide = (by) => {
      const board = boardElement()
      const at = Math.max(0, Math.min(data.columns.length - 1, columnInSight.value + by))
      const column = board && board.querySelectorAll('.column')[at]
      if (!column) {
        return
      }
      facing.value = at
      board.scrollTo({ left: column.offsetLeft, behavior: reducedMotion() ? 'auto' : 'smooth' })
    }

    const wanted = computed(() => [...new Set([...parts.fields, ...(group.value ? [group.value.name] : []), ...(ordered ? ['sequence'] : [])])])
    const groupedBy = () => group.value.name + (group.value.by ? `:${group.value.by}` : '')
    const within = (column) => {
      const own = group.value ? inGroup(group.value.name, column.value, group.value.by, group.value.field.type) : []
      return and(search.domain(), own, column.only ? [[parts.progress.field, '=', column.only]] : [])
    }
    const more = (column) => column.records.length < (column.only ? column.progress[column.only] || 0 : column.count)

    async function fill(column, upTo = column.asked) {
      const turn = (column.turn = (column.turn || 0) + 1) // an answer that comes after a later question is dropped
      column.loading = true
      await attempt(async () => {
        const offset = column.records.length
        const got = await ask(model, 'search', { domain: within(column), fields: wanted.value, offset, limit: upTo - offset, order: search.view.order || undefined })
        if (column.turn !== turn) {
          return
        }
        const there = new Set(column.records.map((record) => record.id)) // someone else may have moved one meanwhile
        column.records.push(...got.records.filter((record) => !there.has(record.id)))
      })
      if (column.turn === turn) {
        column.loading = false
      }
    }
    const next = (column) => !column.loading && more(column) && fill(column, column.records.length + PAGE)

    async function counts(columns = data.columns) {
      if (parts.progress && group.value) {
        const got = await ask(model, 'read_group', { domain: search.domain(), groupby: [groupedBy(), parts.progress.field], aggregates: ['__count'] })
        takeProgress(columns, got.groups)
      }
    }

    const place = () => `${action.id}/${action.active}/${JSON.stringify([search.view, group.value && group.value.name])}`
    let shownAt = ''
    let asked = 0
    // Reads the board. `kept`: how it was (boardNow), so that it comes back with the same folds and
    // cards. The columns on screen stay until the new ones are complete, so that cards slide and
    // nothing blinks; the first time they show at once and fill.
    async function load(kept = null) {
      const mine = ++asked
      begin()
      await attempt(async () => {
        let columns
        if (!group.value) {
          const count = (await ask(model, 'count', { domain: search.domain() })).count
          const before = kept && kept.columns['']
          columns = [{ key: '', value: null, label: '', count, sum: 0, folded: false, only: '', records: [], asked: (before && before.shown) || PAGE * 2, loading: true, progress: {} }]
        } else {
          const sum = parts.progress && parts.progress.sum
          const got = await ask(model, 'read_group', { domain: search.domain(), groupby: [groupedBy()], aggregates: ['__count', ...(sum ? [`${sum}:sum`] : [])], expand: true })
          columns = columnsOf(got, group.value.field, group.value.by, kept)
        }
        if (linked.value) {
          stages.value = (await loadViews(linked.value.model, [[false, 'form']]).catch(() => ({ may: {} }))).may
        }
        columns = reactive(columns)
        const filled = () => Promise.all([counts(columns), ...columns.filter((column) => !column.folded).map((column) => fill(column))])
        if (data.ready) {
          await filled()
        }
        if (mine !== asked) {
          return
        }
        data.columns = columns
        data.count = columns.reduce((total, column) => total + column.count, 0)
        shownAt = place()
        if (!data.ready) {
          data.ready = true
          await filled()
        }
        await nextTick()
        const board = boardElement()
        if (kept && board) {
          board.scrollLeft = kept.left
          board.querySelectorAll('.column-cards').forEach((element) => (element.scrollTop = kept.tops[element.dataset.key] || 0))
        }
        noteColumn()
      })
      data.ready = true
    }
    const refresh = () => load(boardNow())

    // ---- what is changed on the cards ------------------------------------------------------

    // What the server has of a card, read again: after a clash it shows theirs, not what was dragged.
    async function readAgain(record) {
      // asked once: what the server has of this card now, after the refusal
      const got = await attempt(() => api.model(model, 'read', { ids: [record.id], fields: wanted.value }))
      if (got && got.records[0]) {
        Object.assign(record, got.records[0])
      }
    }

    async function change(record, name, value) {
      const before = record[name]
      record[name] = value
      data.menu = null
      const values = { [name]: value }
      let clashed = false
      const done = await attempt(async () => {
        try {
          await api.model(model, 'write', { ids: [record.id], values, was: valuesAsShown(values, { [name]: before }, fields) })
          return true
        } catch (problem) {
          if (problem.kind === 'ChangedMeanwhile') {
            clashed = true
          }
          throw problem
        }
      })
      if (!done) {
        record[name] = before
        if (clashed) {
          await readAgain(record)
          if (group.value && (name === group.value.name || (parts.progress && name === parts.progress.field))) {
            await refresh()
          }
        }
      } else if (group.value && (name === group.value.name || (parts.progress && name === parts.progress.field))) {
        await refresh()
      }
    }

    // A card put at its place among these ids, with new values where it changed column. The server
    // does the move and the order in one step. `original`: what the board showed of those values.
    async function placeCard(id, ids, values, original) {
      const order = search.view.order ? [] : ids
      const was = valuesAsShown(values, original, fields)
      let clashed = false
      const done = await attempt(async () => {
        try {
          if (ordered) {
            await api.model(model, 'resequence', { ids: order, moved: { id, values, was } })
          } else if (Object.keys(values).length) {
            await api.model(model, 'write', { ids: [id], values, was })
          }
          return true
        } catch (problem) {
          if (problem.kind === 'ChangedMeanwhile') {
            clashed = true
          }
          throw problem
        }
      })
      return { saved: Boolean(done), clashed }
    }
    // Puts a card back in the column and at the place it had before a move the server refused.
    function putBack(record, from, to, before) {
      if (from === to) {
        const now = from.records.findIndex((one) => one.id === record.id)
        if (now >= 0) {
          const [card] = from.records.splice(now, 1)
          from.records.splice(Math.min(Math.max(0, before.indexOf(record.id)), from.records.length), 0, card)
        }
        return
      }
      const now = to.records.findIndex((one) => one.id === record.id)
      if (now >= 0) {
        to.records.splice(now, 1)
        to.count -= 1
      }
      from.records.splice(Math.min(Math.max(0, before.indexOf(record.id)), from.records.length), 0, record)
      from.count += 1
    }
    // A card moved into another column or to another place in its own, by a drop or its menu. The
    // answer is what takes it back, whatever the board is grouped by then; null when it refused.
    async function put(record, from, to, ids, before) {
      const name = group.value.name
      const old = { ...record }
      const moved = from.key !== to.key
      if (!moved && !reorderable.value) {
        await refresh() // no order is kept: the card goes back to where the server has it
        return null
      }
      if (ids[ids.length - 1] === record.id && more(to)) {
        await fill(to, to.records.length + PAGE) // there are more below: it stays above those
        ids = to.records.map((one) => one.id)
      }
      const placed = await placeCard(record.id, ids, moved ? { [name]: to.value === undefined ? null : to.value } : {}, old)
      if (!placed.saved) {
        if (placed.clashed) {
          putBack(record, from, to, before)
          await readAgain(record)
        } else {
          await refresh()
        }
        return null
      }
      if (!moved) {
        return null
      }
      // What else the move changed on the card (its state, say) is read back.
      // asked once: what the person just moved; the column itself is followed
      const got = await attempt(() => api.model(model, 'read', { ids: [record.id], fields: wanted.value }))
      Object.assign(record, (got && got.records[0]) || {})
      await attempt(() => counts())
      return async () => {
        const changed = wanted.value.filter((key) => key !== 'sequence' && !fields[key].readonly && !sameValue(old[key], record[key], fields[key]))
        const values = Object.fromEntries(changed.map((key) => [key, toServer(old[key], fields[key])]))
        const restored = { ...values, [name]: from.value === undefined ? null : from.value }
        const result = await placeCard(record.id, before, restored, record)
        if (result.clashed) {
          await readAgain(record)
        }
        await refresh()
      }
    }

    // A card taken out of `from` and put at place `at` in `to` on screen. A move the server refuses
    // is read back from it by put().
    function relocate(record, from, to, at) {
      const now = from.records.findIndex((one) => one.id === record.id)
      if (now < 0 || (to === from && now === at)) {
        return
      }
      const [card] = from.records.splice(now, 1)
      from.count -= 1
      to.records.splice(at, 0, card)
      to.count += 1
    }

    // Saves a card now standing in `to` with the same call whether it was dropped there or moved
    // from its card's menu. `before` is the order of `from` before the move.
    async function settledMove(record, from, to, before) {
      const ids = to.records.map((one) => one.id)
      if (to === from && ids.join() === before.join()) {
        return
      }
      const back = await put(record, from, to, ids, before)
      if (back) {
        offerUndo(t('Moved to {0}', to.label || t('None')), back)
      }
    }

    function pick(event, record, column) {
      if (event.target.closest('button, input, a, .state-list, .card-menu')) {
        return
      }
      const snapshot = data.columns.map((one) => ({ one, records: [...one.records], count: one.count }))
      const before = column.records.map((one) => one.id)
      let here = column
      const take = (to, at) => {
        relocate(record, here, to, at)
        here = to
      }
      const columnAt = (x, y) => document.elementsFromPoint(x, y).map((element) => element.closest('.column')).find(Boolean)
      dragFrom(event, {
        take: event.currentTarget,
        start: () => {
          data.lifted = record.id
          data.menu = null
        },
        move: (x, y) => {
          const over = columnAt(x, y)
          const to = over && data.columns.find((one) => one.key === over.dataset.key)
          if (!to || (to === here && !reorderable.value)) {
            return
          }
          if (to.folded) {
            take(to, 0)
            return
          }
          const list = over.querySelector('.column-cards')
          // Where the cards stand, not where they are drawn while they slide.
          const middles = [...list.querySelectorAll('.card[data-id]:not(.lifted)')].map((card) => card.offsetTop + card.offsetHeight / 2)
          take(to, placeAt(middles, y - list.getBoundingClientRect().top + list.scrollTop))
        },
        scrollers: (x, y) => [boardElement(), ...document.elementsFromPoint(x, y).filter((element) => element.classList.contains('column-cards'))].filter(Boolean),
        settle: () => boardElement() && boardElement().querySelector(`.card[data-id="${record.id}"]`),
        cancel: () => {
          data.lifted = 0
          snapshot.forEach(({ one, records, count }) => Object.assign(one, { records, count }))
        },
        drop: async () => {
          data.lifted = 0
          await settledMove(record, column, here, before)
        },
      })
    }

    // ---- new cards --------------------------------------------------------------------------

    const quickName = Object.hasOwn(fields, 'name') && fields.name.type === 'char' && !fields.name.readonly
    function startNew(column) {
      if (!parts.quick || !quickName || !group.value) {
        return column && group.value && !group.value.by && column.value ? search.openNew({ [group.value.name]: column.value }) : search.open('new')
      }
      const into = column || data.columns.find((one) => !one.folded && one.key) || data.columns.find((one) => !one.folded)
      if (!into) {
        return search.open('new')
      }
      data.typed = ''
      data.quick = into.key
      return undefined
    }
    async function quickMake(column) {
      const name = data.typed.trim()
      if (!name) {
        data.quick = null
        return
      }
      data.typed = ''
      await attempt(async () => {
        const given = Object.entries(defaults).map(([key, value]) => [key.slice(8), value])
        const values = { ...Object.fromEntries(given.filter(([key]) => Object.hasOwn(fields, key))), name }
        if (!group.value.by && column.value !== null) {
          values[group.value.name] = column.value
        }
        const made = await api.model(model, 'create', { values, context: defaults })
        // asked once: what the person just made; the column itself is followed
        const got = await api.model(model, 'read', { ids: [made.id], fields: wanted.value })
        column.records.unshift(...got.records)
        column.count += 1
        data.count += 1
        await counts()
      })
    }

    // ---- the columns themselves, when each is a record ---------------------------------------

    async function fold(column) {
      column.folded = !column.folded
      data.menu = null
      if (!column.folded && column.records.length < Math.min(column.count, PAGE)) {
        await fill(column, PAGE)
      }
    }
    // The bar's parts: one pressed shows only the cards it stands for; pressed again, all of them.
    async function only(column, value) {
      column.only = column.only === value ? '' : value
      column.records = []
      await fill(column, PAGE)
    }
    const startNaming = (column) => {
      data.menu = null
      data.typed = column.label
      data.naming = column.key
    }
    async function rename(column) {
      if (data.naming !== column.key) {
        return
      }
      const name = data.typed.trim()
      data.naming = null
      if (name && name !== column.label && (await attempt(() => api.model(linked.value.model, 'write', { ids: [column.value], values: { name } }).then(() => true)))) {
        column.label = name
      }
    }
    const startAdding = () => {
      data.typed = ''
      data.adding = true
    }
    async function addColumn() {
      const name = data.typed.trim()
      data.typed = ''
      if (!name) {
        data.adding = false
        return
      }
      const made = await attempt(() => api.model(linked.value.model, 'create', { values: { name }, context: defaults }))
      if (made) {
        data.columns.push(...columnsOf({ groups: [[[made.id, name], 0, 0]] }, linked.value, '', null).map((column) => ({ ...column, loading: false })))
        await reorder()
      }
    }
    const reorder = () => attempt(() => api.model(linked.value.model, 'resequence', { ids: data.columns.filter((column) => column.value).map((column) => column.value) }))
    async function dropColumn(column) {
      data.menu = null
      if ((await sure(t('Delete the column {0}?', column.label), t('Delete'), true)) && (await attempt(() => api.model(linked.value.model, 'unlink', { ids: [column.value] }).then(() => true)))) {
        await refresh()
      }
    }
    function pickColumn(event, column) {
      if (!linked.value || !column.value || !stages.value.write || event.target.closest('button, input, .card-menu')) {
        return
      }
      const before = [...data.columns]
      dragFrom(event, {
        take: event.currentTarget.closest('.column'),
        start: () => (data.lifted = `c${column.key}`),
        move: (x) => {
          const board = boardElement()
          const others = [...board.querySelectorAll('.column[data-key]')].filter((element) => element.dataset.key !== column.key)
          const at = placeAt(others.map((element) => element.offsetLeft + element.offsetWidth / 2), x - board.getBoundingClientRect().left + board.scrollLeft)
          const rest = data.columns.filter((one) => one.key !== column.key)
          rest.splice(rest.length && !rest[0].value ? Math.max(at, 1) : at, 0, column) // the column of no value stays first
          if (rest.some((one, index) => one.key !== data.columns[index].key)) {
            data.columns = rest
          }
        },
        scrollers: () => [boardElement()],
        settle: () => boardElement() && boardElement().querySelector(`.column[data-key="${column.key}"]`),
        cancel: () => {
          data.lifted = 0
          data.columns = before
        },
        drop: () => {
          data.lifted = 0
          reorder()
        },
      })
    }

    // ---- the cards' own buttons, and the way in and out ---------------------------------------

    // The other columns a movable card may go to; none where dragging is not offered.
    const movesFor = (column) => (movable.value ? data.columns.filter((one) => one.key !== column.key) : [])
    // Moves a card to the end of another column from its card's menu, as dropping it there does.
    async function moveTo(record, from, to) {
      if (!movable.value || !to || to.key === from.key) {
        return
      }
      data.menu = null
      const before = from.records.map((one) => one.id)
      relocate(record, from, to, to.records.length)
      await settledMove(record, from, to, before)
    }

    const everyCard = () => data.columns.flatMap((column) => column.records.map((record) => record.id))
    const openCard = (record) => (parts.opens ? search.openAction(record.id, parts.opens) : search.open(record.id, everyCard()))
    const press = async (record, attrs) => {
      data.menu = null
      if (attrs.type === 'open' || attrs.type === 'edit') {
        await search.open(record.id, everyCard())
      } else if (attrs.type === 'action') {
        await search.openAction(record.id, attrs.name)
      } else if (attrs.type === 'object' && (!attrs.confirm || (await sure(attrs.confirm, attrs.string || t('Go on'))))) {
        await attempt(() => api.model(model, `call/${encodeURIComponent(attrs.name)}`, { ids: [record.id] }))
        await refresh()
      }
    }
    async function remove(record) {
      data.menu = null
      if ((await sure(t('Delete this record? This cannot be undone.'), t('Delete'), true)) && (await attempt(() => api.model(model, 'unlink', { ids: [record.id] }).then(() => true)))) {
        await refresh()
      }
    }
    provide('board', { fields, may, names: action.names, change, press })

    const listsOnScreen = () => [...(boardElement() ? boardElement().querySelectorAll('.column-cards') : [])]
    const boardNow = () => ({
      columns: Object.fromEntries(data.columns.map((column) => [column.key, { folded: column.folded, only: column.only, shown: Math.max(column.records.length, PAGE) }])),
      left: boardElement() ? boardElement().scrollLeft : 0,
      tops: Object.fromEntries(listsOnScreen().map((element) => [element.dataset.key, element.scrollTop])),
    })
    const NEAR = 400 // how far from a column's end its next cards are asked for, in pixels
    const scrolled = (event, column) => {
      const { scrollHeight, scrollTop, clientHeight } = event.target
      if (scrollHeight - scrollTop - clientHeight < NEAR) {
        next(column)
      }
    }
    // A press beside an open menu closes it.
    const away = (event) => {
      if (data.menu !== null && !event.target.closest('.card-menu, .card-more, .column-tools')) {
        data.menu = null
      }
    }
    onMounted(() => {
      window.addEventListener('pointerdown', away, true)
      load(keptBoard(place()))
    })
    onBeforeUnmount(() => {
      window.removeEventListener('pointerdown', away, true)
      if (shownAt) {
        keepBoard(shownAt, boardNow())
      }
    })
    const toggleMenu = (key) => (data.menu = data.menu === key ? null : key)
    const hasMenu = computed(() => Boolean(parts.menu) || Boolean(may.unlink) || (movable.value && data.columns.length > 1))
    const bar = (column) => barOf(column, parts.progress, fields[parts.progress.field].selection)
    return {
      root, data, live, parts, fields, may, group, linked, movable, stages, staggerOf, formatNumber, more, next, pick, pickColumn, startNew, quickMake, fold, only, change,
      canSlide, columnInSight, slide, noteColumn,
      startNaming, rename, startAdding, addColumn, dropColumn, movesFor, moveTo, openCard, remove, toggleMenu, hasMenu, bar, scrolled,
    }
  },
}
</script>

<template>
<div class="board-page">
  <control-panel :crumbs="crumbs">
    <template #left><button v-if="may.create" class="btn primary" @click="startNew(null)">{{ t('New') }}</button></template>
    <template #right><span class="pager"><span class="pager-text"><record-count :count="data.count" :action="action"></record-count></span></span></template>
  </control-panel>
  <tile-strip :arch="screens.kanban" :names="action.names"></tile-strip>
  <div v-if="canSlide" class="board-nav">
    <button class="btn icon" type="button" :disabled="columnInSight <= 0" :title="t('Previous column')" :aria-label="t('Previous column')" @click="slide(-1)">‹</button>
    <span class="board-nav-text">{{ formatNumber(columnInSight + 1) }} / {{ formatNumber(data.columns.length) }}</span>
    <button class="btn icon" type="button" :disabled="columnInSight >= data.columns.length - 1" :title="t('Next column')" :aria-label="t('Next column')" @click="slide(1)">›</button>
  </div>
  <div v-if="data.ready && !group" ref="root" class="board plain">
    <div v-for="column in data.columns" :key="column.key" class="column-cards cards-grid" :data-key="column.key" @scroll.passive="scrolled($event, column)">
      <kanban-card v-for="(record, at) in column.records" :key="record.id" :class="{ lit: live.lit.has(record.id) }" :record="record" :parts="parts" :at="at" :menu="data.menu === record.id" :has-menu="hasMenu" :may-delete="may.unlink" @open="openCard(record)" @menu="toggleMenu(record.id)" @remove="remove(record)"></kanban-card>
      <div v-if="!column.count" class="empty">{{ t('No records match.') }}</div>
    </div>
  </div>
  <transition-group v-else-if="data.ready" ref="root" tag="div" name="column" class="board" :class="{ lifting: data.lifted }" @scroll.passive="noteColumn">
    <section v-for="(column, place) in data.columns" :key="column.key" class="column" :class="{ folded: column.folded, lifted: data.lifted === 'c' + column.key }" :data-key="column.key" :style="{ '--i': staggerOf(place, 45) }" :aria-label="column.label || t('None')" @click="column.folded && fold(column)">
      <header class="column-head" :class="{ grab: linked && column.value && stages.write }" @pointerdown="pickColumn($event, column)">
        <input v-if="data.naming === column.key" v-model="data.typed" v-focus class="f-input" :aria-label="t('Rename')" @keyup.enter="rename(column)" @keyup.esc="data.naming = null" @blur="rename(column)">
        <h2 v-else class="column-name">{{ column.label || t('None') }}</h2>
        <span v-if="!column.folded" class="column-tools">
          <button class="btn icon quiet" type="button" :title="t('Column')" :aria-label="t('Column')" @click.stop="toggleMenu('c' + column.key)">⚙</button>
          <button v-if="may.create" class="btn icon quiet" type="button" :title="t('New')" :aria-label="t('New')" @click.stop="startNew(column)">+</button>
        </span>
        <span v-if="data.menu === 'c' + column.key" class="card-menu" @click.stop>
          <button class="k-link" type="button" @click="fold(column)">{{ t('Fold') }}</button>
          <button v-if="linked && column.value && stages.write" class="k-link" type="button" @click="startNaming(column)">{{ t('Rename') }}</button>
          <button v-if="linked && column.value && stages.unlink" class="k-link danger" type="button" @click="dropColumn(column)">{{ t('Delete') }}</button>
        </span>
        <span class="column-count"><count-up :value="parts.progress && parts.progress.sum ? column.sum : column.count" :show="formatNumber"></count-up></span>
        <span v-if="!column.folded && parts.progress" class="column-bar">
          <button v-for="part in bar(column)" :key="part.value" class="bar-part" :class="[part.tone, { on: part.value && column.only === part.value }]" type="button" :style="{ flexGrow: part.share }" :title="(part.label || t('Other')) + ': ' + formatNumber(part.count)" :aria-label="(part.label || t('Other')) + ': ' + formatNumber(part.count)" :disabled="!part.value" @click.stop="only(column, part.value)"></button>
        </span>
      </header>
      <div v-if="!column.folded" class="column-cards" :data-key="column.key" @scroll.passive="scrolled($event, column)">
        <form v-if="data.quick === column.key" class="card quick" @submit.prevent="quickMake(column)">
          <input v-model="data.typed" v-focus class="f-input" :placeholder="fields.name.label" :aria-label="fields.name.label" @keyup.esc="data.quick = null">
          <div class="quick-buttons"><button class="btn primary" type="submit">{{ t('Add') }}</button><button class="btn" type="button" @click="data.quick = null">{{ t('Discard') }}</button></div>
        </form>
        <transition-group name="card" tag="div" class="card-stack">
          <kanban-card v-for="(record, at) in column.records" :key="record.id" :class="{ lifted: data.lifted === record.id, grab: movable, lit: live.lit.has(record.id) }" :record="record" :parts="parts" :at="at" :menu="data.menu === record.id" :has-menu="hasMenu" :may-delete="may.unlink" :moves="movesFor(column)"
            @pointerdown="movable && pick($event, record, column)" @open="openCard(record)" @menu="toggleMenu(record.id)" @remove="remove(record)" @move="moveTo(record, column, $event)"></kanban-card>
        </transition-group>
        <button v-if="more(column) && !column.loading" class="btn quiet load-more" type="button" @click="next(column)">{{ t('Load more') }}</button>
      </div>
    </section>
    <section v-if="linked && parts.newColumns && stages.create" key="+" class="column new">
      <button v-if="!data.adding" class="column-add" type="button" @click="startAdding">+ {{ linked.label }}</button>
      <form v-else class="column-form" @submit.prevent="addColumn">
        <input v-model="data.typed" v-focus class="f-input" :placeholder="linked.label" :aria-label="linked.label" @keyup.esc="data.adding = false">
        <div class="quick-buttons"><button class="btn primary" type="submit">{{ t('Add') }}</button><button class="btn" type="button" @click="data.adding = false">{{ t('Discard') }}</button></div>
      </form>
    </section>
  </transition-group>
  <div v-else class="empty">{{ t('Cooking...') }}</div>
</div>
</template>
