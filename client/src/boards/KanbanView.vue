<script>
// A model's records as cards on a board, drawn from its kanban view. Grouped, it has a column per
// group: cards are dragged between them and into a new order, columns fold, move, and are made and
// renamed by whoever may. A column loads more cards as one scrolls it, and a board one comes back
// to is as it was left. Not grouped, the cards fill the screen.
import { computed, markRaw, nextTick, onBeforeUnmount, onMounted, provide, reactive, ref, shallowRef, watch } from 'vue'

import { api } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { changesInPlace } from '../shared/change-in-place.js'
import { and, inGroup, or } from '../shared/domain.js'
import { device } from '../shared/device.js'
import { dragFrom } from '../shared/drag.js'
import { catalogOf } from './catalog.js'
import { PAGE, barOf, boardParts, columnsOf, keepBoard, keptBoard, placeAt, takeProgress, withFolds } from './kanban.js'
import { followAction } from '../shared/actions.js'
import { formatNumber } from '../server/moments.js'
import { amountText, isMany } from '../shared/format.js'
import { currencyTotals } from '../shared/money.js'
import { reducedMotion, staggerOf } from '../shared/motion.js'
import { questions } from '../shared/newest.js'
import { useSearch } from '../search/search.js'
import { attempt, currencyOf, loadViews, offerUndo, sure } from '../shared/store.js'
import { valuesAsShown } from '../shared/shown-values.js'
import { saveToTakeBack } from '../shared/taking-back.js'
import { t } from '../shared/texts.js'
import { offered } from '../views/views.js'
import { focus } from '../shared/focus.js'
import { givenForLife } from '../shared/for-life.js'
import ControlPanel from '../search/ControlPanel.vue'
import CountUp from '../shared/CountUp.vue'
import KanbanCard from './KanbanCard.vue'
import MenuDrop from '../shared/MenuDrop.vue'
import RecordCount from '../search/RecordCount.vue'
import TileStrip from './TileStrip.vue'

const COLUMNS = 80 // asked for at a time: a board grouped by a customer of thousands shows the first, and a button for more

export default {
  name: 'KanbanView',
  components: { ControlPanel, CountUp, KanbanCard, MenuDrop, RecordCount, TileStrip },
  directives: { focus },
  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },

  setup(props, { expose }) {
    expose({})
    const { action, screens, kind } = givenForLife(props, 'action', 'screens', 'kind')
    const { fields } = screens
    const model = action.res_model
    useDebugScreen({
      model,
      viewType: kind || 'kanban',
      viewId: screens.ids?.[kind || 'kanban'] || 0,
      actionId: Number(action.id) || 0,
      fields,
    })
    const parts = boardParts(screens.kanban, fields)
    const may = offered(screens.kanban, screens.may)
    const search = useSearch(props)
    const { ask, begin, state: live } = search.live
    const root = ref(null) // the board's own element
    const data = reactive({ columns: [], count: 0, ready: false, menu: null, quick: null, typed: '', naming: null, adding: false, lifted: 0, wide: COLUMNS, cut: false })
    const defaults = Object.fromEntries(Object.entries(action.context).filter(([key]) => key.startsWith('default_')))

    // What the columns are to be: the grouping chosen in the search panel, or the view's own.
    const chosen = computed(() => {
      const searched = search.grouping.value
      const [name, part = ''] = searched ? [searched.field, searched.by] : parts.groupBy.split(':')
      return Object.hasOwn(fields, name) ? { field: fields[name], name, by: ['date', 'datetime'].includes(fields[name].type) ? part || 'month' : '' } : null
    })
    // What the columns shown are: their values belong to it, and stay on the screen until those of another grouping are there. Whatever
    // is done with a column asks this, or the column (its `group`), and never what is chosen by now.
    const group = shallowRef(null)
    const linkOf = (grouping) => (grouping && grouping.field.type === 'many2one' ? grouping.field : null)
    const linked = computed(() => linkOf(group.value))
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
      const board = root.value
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
    const slideTo = (at) => {
      const board = root.value
      const column = board && board.querySelectorAll('.column')[at]
      if (!column) {
        return
      }
      facing.value = at
      board.scrollTo({ left: column.offsetLeft, behavior: reducedMotion() ? 'auto' : 'smooth' })
    }
    let pressedFor = -1 // the column an arrow was pressed for, until the board stands still
    const slide = (by) => {
      const from = pressedFor < 0 ? columnInSight.value : pressedFor
      pressedFor = Math.max(0, Math.min(data.columns.length - 1, from + by))
      slideTo(pressedFor)
    }
    const forgetPressed = () => {
      pressedFor = -1
    }
    // A board that still slides after a finger goes on to its own column and drops what an arrow asked for: asked again then.
    const stoodStill = () => {
      noteColumn()
      const again = pressedFor
      forgetPressed()
      if (again >= 0 && again !== columnInSight.value) {
        slideTo(again)
      }
    }

    const wantedOf = (grouping) => [...new Set([...parts.fields, ...(grouping ? [grouping.name] : []), ...(ordered ? ['sequence'] : [])])]
    const wanted = computed(() => wantedOf(group.value))
    const textOf = (grouping) => (grouping ? grouping.name + (grouping.by ? `:${grouping.by}` : '') : '')
    const ownOf = ({ group: by, value }) => (by ? inGroup(by.name, value, by.by, by.field.type) : [])
    const within = (column) => {
      const own = ownOf(column)
      return and(search.domain(), own, column.only ? [[parts.progress.field, '=', column.only]] : [])
    }
    const more = (column) => column.records.length < (column.only ? column.progress[column.only] || 0 : column.count)

    async function fill(column, upTo = column.asked) {
      const turn = (column.turn || 0) + 1 // an answer that comes after a later question is dropped
      Object.assign(column, { turn, loading: true })
      await attempt(async () => {
        const offset = column.records.length
        const got = await ask(model, 'search', { domain: within(column), fields: wantedOf(column.group), offset, limit: upTo - offset, order: search.view.order || undefined })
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
    const showMore = (column) => !column.loading && more(column) && fill(column, column.records.length + PAGE)

    async function counts(columns = data.columns, cut = data.cut) {
      const by = columns.length ? columns[0].group : null
      if (parts.progress && by) {
        // Of a board that shows only the first columns, those: the others may be a million.
        const shown = cut ? or(...columns.map(ownOf)) : []
        const got = await ask(model, 'read_group', { domain: and(search.domain(), shown), groupby: [textOf(by), parts.progress.field], aggregates: ['__count'] })
        takeProgress(columns, got.groups)
      }
    }

    // What stands over a column: the sum its view asks for, with its sign where all of it is in one currency, or how many cards;
    // over a folded one always how many.
    const money = currencyTotals(parts.progress && parts.progress.sum ? [parts.progress.sum] : [], fields)
    const hasSum = (column) => Boolean(parts.progress && parts.progress.sum) && !column.folded
    const headText = (column) => (value) => (hasSum(column) && column.currency && currencyOf(column.currency) ? amountText(value, currencyOf(column.currency)) : formatNumber(value))
    // Which columns of a grouping the person folded or opened: kept beside the board itself, as it holds for every search.
    const foldPlace = (by) => `folds/${action.id}/${action.active}/${textOf(by)}`
    const foldsOf = (by) => keptBoard(foldPlace(by)) || new Map()
    async function fold(column) {
      column.folded = !column.folded
      keepBoard(foldPlace(column.group), new Map([...foldsOf(column.group), [column.key, column.folded]]))
      data.menu = null
      if (!column.folded && column.records.length < Math.min(column.count, PAGE)) {
        await fill(column, PAGE)
      }
    }
    const place = () => `${action.id}/${action.active}/${JSON.stringify([search.view, chosen.value && chosen.value.name])}`
    let shownAt = ''
    const asked = questions()
    // The columns of the board by this grouping, as they are now, not filled yet, and whether there are more; each keeps what it is a column of.
    async function readColumns(by, kept) {
      if (by) {
        const sum = parts.progress && parts.progress.sum
        const got = await ask(model, 'read_group', { domain: search.domain(), groupby: [textOf(by)], aggregates: ['__count', ...(sum ? [`${sum}:sum`, ...money.aggregates] : [])], expand: true, limit: data.wide })
        return { columns: columnsOf(got, by.field, by.by, withFolds(kept, foldsOf(by)), (cells, count) => money.idsIn(cells, count)[sum] || 0).map((column) => ({ ...column, group: markRaw(by) })), cut: Boolean(got.more) }
      }
      const { count } = await ask(model, 'count', { domain: search.domain() })
      const before = kept && kept.columns['']
      return { columns: [{ key: '', value: null, label: '', group: null, count, sum: 0, folded: false, only: '', records: [], asked: (before && before.shown) || PAGE * 2, loading: true, progress: {} }], cut: false }
    }
    // How many cards there are: asked for by itself where not all columns are here, or a card stands in several of them.
    const countOf = async (columns, by, cut) => (cut || (by && isMany(by.field)) ? (await ask(model, 'count', { domain: search.domain() })).count : columns.reduce((total, column) => total + column.count, 0))
    const readStages = async (link) => (link ? (await loadViews(link.model, [[false, 'form']]).catch(() => ({ may: {} }))).may : {})
    const show = (columns, by, rights, { cut, count }) => {
      stages.value = rights
      group.value = by
      Object.assign(data, { columns, cut, count })
      shownAt = place()
    }
    // Reads the board. `kept`: how it was (boardNow), so that it comes back with the same cards; its
    // folds it has by itself. The columns on screen stay until the new ones are complete, so that cards slide and
    // nothing blinks; the first time they show at once and fill.
    async function load(kept = null) {
      const isWanted = asked.begin()
      const by = chosen.value
      begin()
      await attempt(async () => {
        const { columns: found, cut } = await readColumns(by, kept)
        const columns = reactive(found)
        const [rights, count] = await Promise.all([readStages(linkOf(by)), countOf(columns, by, cut)])
        const filled = () => Promise.all([counts(columns, cut), ...columns.filter((column) => !column.folded).map((column) => fill(column))])
        if (data.ready) {
          await filled()
        }
        if (!isWanted()) {
          return
        }
        show(columns, by, rights, { cut, count })
        const folds = foldsOf(by) // one may have been folded or opened while these were read
        await Promise.all(columns.filter((column) => folds.has(column.key) && folds.get(column.key) !== column.folded).map(fold))
        if (!data.ready) {
          data.ready = true
          await filled()
        }
        await nextTick()
        const board = root.value
        if (kept && board) {
          board.scrollLeft = kept.left
          board.querySelectorAll('.column-cards').forEach((element) => (element.scrollTop = kept.tops[element.dataset.key] || 0))
        }
        noteColumn()
      })
      data.ready ||= isWanted() // while a newer question is not answered nothing is said to be there or not
    }
    const listsOnScreen = () => [...(root.value ? root.value.querySelectorAll('.column-cards') : [])]
    const boardNow = () => ({
      columns: Object.fromEntries(data.columns.map((column) => [column.key, { only: column.only, shown: Math.max(column.records.length, PAGE) }])),
      wide: data.wide,
      left: root.value ? root.value.scrollLeft : 0,
      tops: Object.fromEntries(listsOnScreen().map((element) => [element.dataset.key, element.scrollTop])),
    })
    const refresh = () => load(textOf(group.value) === textOf(chosen.value) ? boardNow() : null)
    const widen = () => {
      data.wide += COLUMNS
      return refresh()
    }
    search.follow((quiet) => (quiet ? refresh() : load()), {
      busy: () => Boolean(data.lifted || data.menu !== null || data.quick || data.naming || data.adding),
      records: () => data.columns.flatMap((column) => column.records),
    })

    // ---- what is changed on the cards ------------------------------------------------------

    // What the server has of a card, read again: what a move changed besides, or after a clash theirs, not what was dragged.
    async function readAgain(record) {
      // asked once: what the server has of this card now; the column itself is followed
      const got = await attempt(() => api.model(model, 'read', { ids: [record.id], fields: wanted.value }))
      if (got && got.records[0]) {
        Object.assign(record, got.records[0])
      }
    }

    const inPlace = changesInPlace()
    async function change(record, name, value) {
      const before = record[name]
      data.menu = null
      const values = { [name]: value }
      let clashed = false
      const save = () => attempt(async () => {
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
      if (!(await inPlace(record, name, value, save))) {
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

    // The call that puts a card at its place among these ids, with new values where it changed column. The server does the
    // move and the order in one step. `was`: what the board showed of those values.
    const placing = ({ id, values, was }, ids) => (ordered ? [model, 'resequence', { ids: search.view.order ? [] : ids, moved: { id, values, was } }] : [model, 'write', { ids: [id], values, was }])
    // Does that: `done` is what it gave, null where it was refused; `clashed`, refused because somebody changed the card since.
    async function tryPlacing(work) {
      let clashed = false
      const done = await attempt(async () => {
        try {
          return await work()
        } catch (problem) {
          clashed = problem.status === 409
          throw problem
        }
      })
      return { done: done || null, clashed }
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
    async function put(record, from, to, shown, before) {
      const { name } = from.group
      const old = { ...record }
      const moved = from.key !== to.key
      if (!moved && !reorderable.value) {
        await refresh() // no order is kept: the card goes back to where the server has it
        return null
      }
      const endsShort = shown[shown.length - 1] === record.id && more(to) // there are more below: it stays above those
      if (endsShort) {
        await fill(to, to.records.length + PAGE)
      }
      const ids = endsShort ? to.records.map((one) => one.id) : shown
      const values = moved ? { [name]: to.value === undefined ? null : to.value } : {}
      const changed = { id: record.id, values, was: valuesAsShown(values, old, fields) }
      const kept = wanted.value.filter((key) => key !== 'sequence') // the order goes back by the place it had
      const placed = await tryPlacing(() => (moved ? saveToTakeBack(placing(changed, ids), [changed], kept, fields) : api.model(...placing(changed, ids))))
      if (!placed.done) {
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
      await readAgain(record) // what else the move changed on the card (its state, say)
      await attempt(() => counts())
      return async () => {
        const result = await tryPlacing(() => api.model(...placing(placed.done[0], before)))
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
          const middles = [...list.querySelectorAll('.card[data-id]:not(.lifted)')].map((card) => card.offsetTop + (card.offsetHeight / 2))
          take(to, placeAt(middles, y - list.getBoundingClientRect().top + list.scrollTop))
        },
        scrollers: (x, y) => [root.value, ...document.elementsFromPoint(x, y).filter((element) => element.classList.contains('column-cards'))].filter(Boolean),
        settle: () => root.value && root.value.querySelector(`.card[data-id="${record.id}"]`),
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
    const columnValue = (column) => (isMany(column.group.field) ? [column.value] : column.value) // what a new card in it has
    function startNew(column) {
      if (!parts.quick || !quickName || !group.value) {
        return column && column.group && !column.group.by && column.value ? search.openNew({ [column.group.name]: columnValue(column) }) : search.open('new')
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
        if (!column.group.by && column.value !== null) {
          values[column.group.name] = columnValue(column)
        }
        const made = await api.model(model, 'create', { values, context: defaults })
        // asked once: what the person just made; the column itself is followed
        const got = await api.model(model, 'read', { ids: [made.id], fields: wantedOf(column.group) })
        column.records.unshift(...got.records)
        column.count += 1
        data.count += 1
        await counts()
      })
    }

    // ---- the columns themselves, when each is a record ---------------------------------------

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
    const renamed = changesInPlace()
    async function rename(column) {
      if (data.naming !== column.key) {
        return
      }
      const name = data.typed.trim()
      data.naming = null
      if (name && name !== column.label) {
        await renamed(column, 'label', name, () => attempt(() => api.model(linkOf(column.group).model, 'write', { ids: [column.value], values: { name } }).then(() => true)))
      }
    }
    const startAdding = () => {
      data.typed = ''
      data.adding = true
    }
    // Keeps the columns in the order they stand in.
    const reorder = () => {
      const records = data.columns.filter((column) => column.value)
      return records.length ? attempt(() => api.model(linkOf(records[0].group).model, 'resequence', { ids: records.map((column) => column.value) })) : null
    }
    async function addColumn() {
      const name = data.typed.trim()
      data.typed = ''
      if (!name) {
        data.adding = false
        return
      }
      const by = group.value
      const made = await attempt(() => api.model(linkOf(by).model, 'create', { values: { name }, context: defaults }))
      if (made && by === group.value) {
        data.columns.push(...columnsOf({ groups: [[[made.id, name], 0, 0]] }, by.field, '', null).map((column) => ({ ...column, group: by, loading: false })))
        await reorder()
      }
    }
    async function dropColumn(column) {
      data.menu = null
      if ((await sure(t('Delete the column {0}?', column.label), t('Delete'), true)) && (await attempt(() => api.model(linkOf(column.group).model, 'unlink', { ids: [column.value] }).then(() => true)))) {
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
          const board = root.value
          const others = [...board.querySelectorAll('.column[data-key]')].filter((element) => element.dataset.key !== column.key)
          const at = placeAt(others.map((element) => element.offsetLeft + (element.offsetWidth / 2)), x - board.getBoundingClientRect().left + board.scrollLeft)
          const rest = data.columns.filter((one) => one.key !== column.key)
          rest.splice(rest.length && !rest[0].value ? Math.max(at, 1) : at, 0, column) // the column of no value stays first
          if (rest.some((one, index) => one.key !== data.columns[index].key)) {
            data.columns = rest
          }
        },
        scrollers: () => [root.value],
        settle: () => root.value && root.value.querySelector(`.column[data-key="${column.key}"]`),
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

    const everyCard = () => [...new Set(data.columns.flatMap((column) => column.records.map((record) => record.id)))]
    // Opened from an order, a press on a product puts one more of it there.
    const catalog = parts.catalogOf && action.active ? catalogOf(parts.catalogOf, action.active) : null
    if (catalog) {
      watch(everyCard, (ids) => catalog.show(ids))
    }
    const openRecord = (record) => (parts.opens ? search.openFrom(record.id, parts.opens) : search.open(record.id, everyCard()))
    const openCard = (record) => (catalog ? catalog.add(record.id, 1) : openRecord(record))
    const press = async (record, attrs) => {
      data.menu = null
      if (attrs.type === 'open' || attrs.type === 'edit') {
        await search.open(record.id, everyCard())
      } else if (attrs.type === 'action') {
        await search.openFrom(record.id, attrs.name)
      } else if (attrs.type === 'object' && (!attrs.confirm || (await sure(attrs.confirm, attrs.string || t('Go on'))))) {
        const got = await attempt(() => api.model(model, `call/${encodeURIComponent(attrs.name)}`, { ids: [record.id] }))
        await followAction(got && got.result, search.opening(record.id, refresh))
      }
    }
    async function remove(record) {
      data.menu = null
      if ((await sure(t('Delete this record? This cannot be undone.'), t('Delete'), true)) && (await attempt(() => api.model(model, 'unlink', { ids: [record.id] }).then(() => true)))) {
        await refresh()
      }
    }
    provide('board', { fields, may, names: action.names, change, press, catalog })
    const NEAR = 400 // how far from a column's end its next cards are asked for, in pixels
    const scrolled = (event, column) => {
      const { scrollHeight, scrollTop, clientHeight } = event.target
      if (scrollHeight - scrollTop - clientHeight < NEAR) {
        showMore(column)
      }
    }
    onMounted(() => {
      const kept = keptBoard(place())
      data.wide = (kept && kept.wide) || COLUMNS
      return load(kept)
    })
    onBeforeUnmount(() => {
      if (shownAt) {
        keepBoard(shownAt, boardNow())
      }
    })
    const toggleMenu = (key) => (data.menu = data.menu === key ? null : key) // of a card its record's id, of a column 'c' and its key
    const hasMenu = computed(() => Boolean(parts.menu) || Boolean(may.unlink) || (movable.value && data.columns.length > 1))
    const bar = (column) => barOf(column, parts.progress, fields[parts.progress.field].selection)
    return {
      t,
      root, data, live, parts, fields, may, group, linked, movable, stages, staggerOf, currencyOf, hasSum, headText, formatNumber, more, showMore, pick, pickColumn, startNew, quickMake, fold, only, change,
      canSlide, columnInSight, slide, noteColumn, stoodStill, forgetPressed,
      startNaming, rename, widen, startAdding, addColumn, dropColumn, movesFor, moveTo, openCard, remove, toggleMenu, hasMenu, bar, scrolled,
    }
  },
}
</script>

<template>
  <div class="board-page">
    <ControlPanel :crumbs="crumbs">
      <template #left><button v-if="may.create" class="btn primary" type="button" @click="startNew(null)">{{ t('New') }}</button></template>
      <template #right><span class="pager"><span class="pager-text"><RecordCount :count="data.count" :action="action" /></span></span></template>
    </ControlPanel>
    <TileStrip :arch="screens.kanban" :names="action.names" />
    <div v-if="canSlide" class="board-nav">
      <button class="btn icon" type="button" :disabled="columnInSight <= 0" :title="t('Previous column')" :aria-label="t('Previous column')" @click="slide(-1)">‹</button>
      <span class="board-nav-text">{{ formatNumber(columnInSight + 1) }} / {{ formatNumber(data.columns.length) }}</span>
      <button class="btn icon" type="button" :disabled="columnInSight >= data.columns.length - 1" :title="t('Next column')" :aria-label="t('Next column')" @click="slide(1)">›</button>
    </div>
    <div v-if="data.ready && !group" ref="root" class="board plain">
      <div v-for="column in data.columns" :key="column.key" class="cards-grid column-cards" :data-key="column.key" @scroll.passive="scrolled($event, column)">
        <KanbanCard v-for="(record, at) in column.records" :key="record.id" :class="{lit: live.lit.has(record.id)}" :record="record" :parts="parts" :at="at" :menu="data.menu === record.id" :has-menu="hasMenu" :may-delete="may.unlink" @open="openCard(record)" @menu="toggleMenu(record.id)" @remove="remove(record)" />
        <div v-if="!column.count" class="empty">{{ t('No records match.') }}</div>
      </div>
    </div>
    <div v-else-if="data.ready" ref="root" class="board" :class="{lifting: data.lifted}" @scroll.passive="noteColumn" @scrollend.self.passive="stoodStill" @touchstart.passive="forgetPressed">
      <transition-group name="column">
        <section v-for="(column, place) in data.columns" :key="column.key" class="column" :class="{folded: column.folded, lifted: data.lifted === `c${column.key}`}" :data-key="column.key" :style="{'--i': staggerOf(place, 45)}" :aria-label="column.label || t('None')" @click="column.folded && fold(column)">
          <header class="column-head" :class="{grab: linked && column.value && stages.write}" @pointerdown="pickColumn($event, column)">
            <input v-if="data.naming === column.key" v-model="data.typed" v-focus class="f-input" :aria-label="t('Rename')" @keyup.enter="rename(column)" @keyup.esc="data.naming = null" @blur="rename(column)">
            <h2 v-else class="column-name">{{ column.label || t('None') }}</h2>
            <span v-if="!column.folded" class="column-tools">
              <button class="btn icon quiet" type="button" :title="t('Column')" :aria-label="t('Column')" @click.stop="toggleMenu(`c${column.key}`)">⚙</button>
              <button v-if="may.create" class="btn icon quiet" type="button" :title="t('New')" :aria-label="t('New')" @click.stop="startNew(column)">+</button>
            </span>
            <MenuDrop :open="data.menu === `c${column.key}`" :title="column.label || t('Column')" look="card-menu" @close="toggleMenu(`c${column.key}`)" @click.stop>
              <button class="k-link" type="button" @click="fold(column)">{{ t('Fold') }}</button>
              <button v-if="linked && column.value && stages.write" class="k-link" type="button" @click="startNaming(column)">{{ t('Rename') }}</button>
              <button v-if="linked && column.value && stages.unlink" class="danger k-link" type="button" @click="dropColumn(column)">{{ t('Delete') }}</button>
            </MenuDrop>
            <span class="column-count"><CountUp :key="column.folded ? 'cards' : 'head'" :value="hasSum(column) ? column.sum : column.count" :show="headText(column)" :digits="(currencyOf(column.currency) || {digits: 0}).digits" /></span>
            <span v-if="!column.folded && parts.progress" class="column-bar">
              <button v-for="part in bar(column)" :key="part.value" class="bar-part" :class="[part.tone, {on: part.value && column.only === part.value}]" type="button" :style="{flexGrow: part.share}" :title="`${part.label || t('Other')}: ${formatNumber(part.count)}`" :aria-label="`${part.label || t('Other')}: ${formatNumber(part.count)}`" :disabled="!part.value" @click.stop="only(column, part.value)" />
            </span>
          </header>
          <div v-if="!column.folded" class="column-cards" :data-key="column.key" @scroll.passive="scrolled($event, column)">
            <form v-if="data.quick === column.key" class="card quick" @submit.prevent="quickMake(column)">
              <input v-model="data.typed" v-focus class="f-input" :placeholder="fields.name.label" :aria-label="fields.name.label" @keyup.esc="data.quick = null">
              <div class="quick-buttons"><button class="btn primary" type="submit">{{ t('Add') }}</button><button class="btn" type="button" @click="data.quick = null">{{ t('Discard') }}</button></div>
            </form>
            <transition-group name="card" tag="div" class="card-stack">
              <KanbanCard
                v-for="(record, at) in column.records" :key="record.id" :class="{lifted: data.lifted === record.id, grab: movable, lit: live.lit.has(record.id)}" :record="record" :parts="parts" :at="at" :menu="data.menu === record.id" :has-menu="hasMenu" :may-delete="may.unlink" :moves="movesFor(column)"
                @pointerdown="movable && pick($event, record, column)" @open="openCard(record)" @menu="toggleMenu(record.id)" @remove="remove(record)" @move="moveTo(record, column, $event)"
              />
            </transition-group>
            <button v-if="more(column) && !column.loading" class="btn load-more quiet" type="button" @click="showMore(column)">{{ t('Load more') }}</button>
          </div>
        </section>
        <section v-if="data.cut" key="…" class="column new"><button class="column-add" type="button" @click="widen">{{ t('Show more groups') }}</button></section>
        <section v-if="linked && !data.cut && parts.newColumns && stages.create" key="+" class="column new">
          <button v-if="!data.adding" class="column-add" type="button" @click="startAdding">+ {{ linked.label }}</button>
          <form v-else class="column-form" @submit.prevent="addColumn">
            <input v-model="data.typed" v-focus class="f-input" :placeholder="linked.label" :aria-label="linked.label" @keyup.esc="data.adding = false">
            <div class="quick-buttons"><button class="btn primary" type="submit">{{ t('Add') }}</button><button class="btn" type="button" @click="data.adding = false">{{ t('Discard') }}</button></div>
          </form>
        </section>
      </transition-group>
    </div>
    <div v-else class="empty">{{ t('Cooking...') }}</div>
  </div>
</template>
