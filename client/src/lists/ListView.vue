<script>
// A model's records as a table, drawn from its list view: grouping, sorting, and as many lines as there
// are to scroll through. However many records there are, only those in sight are asked for and drawn
// (longlist.js, scrolling.js). On a phone the records are cards (ListCards.vue) and what is picked or typed in has its
// buttons at the bottom.
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from 'vue'

import { api, session } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { useCount } from '../search/counting.js'
import { changesInPlace } from '../shared/change-in-place.js'
import { keepBoard, keptBoard } from '../boards/kanban.js'
import { device } from '../shared/device.js'
import { defaultsOf } from '../forms/editing.js'
import { isMany, isNumber } from '../shared/format.js'
import { CHUNK, MOST, lengthOf, lineCount, linesBetween, missingAmong, newStretch, recordsHeld, stretchReader } from './longlist.js'
import { GROUPS, useListGroups } from './listgroups.js'
import { cardFields, cardLines } from './card-fields.js'
import { cellLook, widthOf } from './cut-text.js'
import { askedTotal, digitsOfTotal, totalText, totalledBy, wordsOfTotal } from './totals.js'
import { noMenu, usePicking } from './picking.js'
import { openJob } from '../jobs/jobs.js'
import { formatNumber } from '../server/moments.js'
import { staggerOf } from '../shared/motion.js'
import { lengthWanted, placesShown, rangeIn, tooLongText, useRange } from './ranges.js'
import { useRowEditing } from './rowediting.js'
import { useScrolling } from './scrolling.js'
import { useSearch } from '../search/search.js'
import { currencyTotals, withCurrencies } from '../shared/money.js'
import { attempt, currencyOf, notify, offerUndo, sure } from '../shared/store.js'
import { boundTo, followAction, runServerAction } from '../shared/actions.js'
import { isAgreed } from '../shared/agreed.js'
import { valuesAsShown } from '../shared/shown-values.js'
import { t } from '../shared/texts.js'
import { askedByPress, buttonsIn, columnNames, firstOrder, forPicked, isCellEmpty, isDoing, listColumns, offered, readNames, rowCells, rowNames, serverActionOf } from '../views/views.js'
import { useShownColumns } from './shown-columns.js'
import { gripIn, withoutGrip } from './row-order.js'
import { useRowOrder } from './row-moves.js'
import RowGrip from './RowGrip.vue'
import { givenForLife } from '../shared/for-life.js'
import ChangeMany from './ChangeMany.vue'
import ColumnsMenu from './ColumnsMenu.vue'
import ControlPanel from '../search/ControlPanel.vue'
import CountUp from '../shared/CountUp.vue'
import FieldCard from '../debug/FieldCard.vue'
import FieldValue from '../fields/FieldValue.vue'
import ListCards from './ListCards.vue'
import ListPages from './ListPages.vue'
import ListPlaces from './ListPlaces.vue'
import RecordCount from '../search/RecordCount.vue'
import RowButtons from './RowButtons.vue'
import RowEditor from './RowEditor.vue'
import RowSheet from './RowSheet.vue'
import TileStrip from '../boards/TileStrip.vue'

// How high a phone's card is: its lines of text, and the room in it and under it. In the styles both are part of --line-high.
const CARD_LINE = 22
const CARD_ROOM = 38
const CARD_BUTTONS = 56 // the line of a card's own buttons, each as high as a thumb needs, and the gap over it

export default {
  name: 'ListView',

  components: {
    ChangeMany, ColumnsMenu, ControlPanel, CountUp, FieldCard, FieldValue, ListCards, ListPages, ListPlaces, RecordCount,
    RowButtons, RowEditor, RowGrip, RowSheet, TileStrip,
  },

  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },

  setup(props, { expose }) {
    expose({})
    const { action, screens, kind } = givenForLife(props, 'action', 'screens', 'kind')
    const { fields } = screens
    const model = action.res_model
    useDebugScreen({
      model,
      viewType: kind || 'list',
      viewId: screens.ids?.[kind || 'list'] || 0,
      actionId: Number(action.id) || 0,
      fields,
    })
    const everyColumn = listColumns(screens.list, fields)
    const columns = withoutGrip(everyColumn)
    const { shown: inTable, optional, chosen, toggle: toggleColumn } = useShownColumns(() => `${model}/${screens.ids?.list || 0}`, () => columns)
    const card = cardFields(columns) // what stands where on a phone's cards
    const cells = computed(() => rowCells(screens.list, inTable.value, action.names)) // the columns shown, and the buttons between them
    const nameCell = computed(() => cells.value.findIndex((cell) => cell.column)) // where a group says its name
    const rowButtons = buttonsIn(rowCells(screens.list, [], action.names)) // all of them, for the cards
    const cardButtons = rowButtons.length ? CARD_BUTTONS : 0
    const search = useSearch(props)
    const { view, domain, grouping, keep, open, live } = search
    const ownOrder = firstOrder(screens.list)
    const orderNow = () => view.order || ownOrder || undefined // what the person chose, else what the list says itself
    const { counted, after: countAfter, show, all: countAll, read: countRead } = useCount(live.ask, model)
    // `parts`: the table cut where its groups begin, or the one part that has no group (longlist.js).
    const data = reactive({ parts: [], sums: {}, currencies: {}, loading: true }) // currencies: the one each sum is in (money.js)
    const whole = computed(() => (data.parts.length && !data.parts[0].group ? data.parts[0].stretch : null)) // the records, when nothing is grouped
    const selected = reactive(new Set())
    const changing = ref(null) // the records whose value is being changed together
    const may = offered(screens.list, screens.may) // what the user may do here and the list offers: no button for the rest

    const summed = columns.filter(totalledBy)
    const money = currencyTotals(summed.map((column) => column.name), fields)
    const sumsOf = (where) => live.ask(model, 'read_group', { domain: where, groupby: [], aggregates: [...summed.map(askedTotal), ...(money.aggregates.length ? ['__count', ...money.aggregates] : [])] })

    // A list that is typed in where it stands: "bottom" or "top" is where a new row goes.
    const place = may.write || may.create ? (screens.list && screens.list.attrs.editable) || '' : ''
    // Every column is read, also one that is not ticked: it is there at once when it is. A cell's condition may name what no column shows.
    // speed: a column that is not ticked is read for nothing; of a computed one that costs time on every page
    const typed = rowNames(screens.list, fields)
    const names = withCurrencies(place ? typed : readNames(screens.list, columns, fields), fields)
    const { readIds, need } = stretchReader(live.ask, model, names)
    const groups = useListGroups({ search, ask: live.ask, data, model, names, summed, orderNow })
    const opened = () => data.parts.filter((part) => part.stretch).map((part) => part.stretch)
    const everyRecord = () => opened().flatMap((stretch) => [...recordsHeld(stretch), undefined])
    const everyId = () => opened().flatMap((stretch) => stretch.ids || recordsHeld(stretch).filter((one) => one && !one.gone).map((one) => one.id))
    const editing = useRowEditing({
      model,
      fields,
      names: typed,
      read: names,
      arch: screens.list,
      defaults: defaultsOf(action),
      records: everyRecord,
    })
    // What is drawn.
    const { whenAtRest, frame, place: spot, long, widths, narrowest, tell, drawn, style, look, goTo, above, below, refit } = useScrolling({ count: () => lineCount(data.parts), card: () => CARD_ROOM + (CARD_LINE * cardLines(card)) + cardButtons })
    // Cards became a table or the other way round, or a column came or went: what was measured is measured again.
    watch(() => [device.phone, columnNames(inTable.value).join()], async () => {
      await nextTick()
      refit()
    })
    const rows = computed(() => linesBetween(data.parts, drawn.value.from, drawn.value.to))
    let noting = 0 // until the place in view is put in the address
    // Once the person scrolls, rows that come into view are simply there: they came in once already, when the list was shown.
    const scrolled = ref(false)
    const scrolledTo = () => {
      scrolled.value = true
      look()
    }

    // The place in view, by its number and by the record on top.
    const placeNow = () => {
      const stretch = whole.value
      if (!stretch.positioned) {
        view.offset = 1 // its place is not known: the address keeps that it is the end
        view.top = 0
        return
      }
      view.offset = stretch.base + spot.first
      const top = stretch.loaded.get(spot.first) || (stretch.ids ? { id: stretch.ids[spot.first] } : null)
      view.top = top && !top.gone ? top.id : 0
    }
    const noteSpot = () => {
      clearTimeout(noting)
      if (whole.value && long.value) {
        placeNow()
      }
      return editing.row.value ? null : keep('replace')
    }
    const press = async (record, at) => {
      if (place && may.write) {
        return editing.edit(record, at)
      }
      await noteSpot() // coming back finds the list where it stands now
      return open(record.id, everyId())
    }
    const startNew = async () => {
      if (!place || grouping.value) {
        return open('new')
      }
      await goTo(place === 'top' ? 0 : lineCount(data.parts))
      return editing.add()
    }
    const putSums = (row = []) => Object.assign(data, { sums: Object.fromEntries(summed.map((column, at) => [column.name, row[at]])), currencies: money.idsIn(row.slice(summed.length + 1), row[summed.length]) })

    // Looking through millions takes a while, and a person may ask for something else meanwhile: what `asking`
    // brings is shown only when it was the last thing asked for.
    let latest = 0
    let shownAt = '' // the search the groups on screen are of, to find again which of them were open
    let moving = 0 // a page turned by record; a newer look or turn says what comes next
    const range = rangeIn(view, () => Boolean(grouping.value)) // the places typed in the counter
    const countedFor = ref(null) // the domain and order `counted` answers for: never another search's number
    const countKey = (conditions, order) => JSON.stringify([conditions || [], order || null])

    // Once the whole count is known, a window that ends with the search gets its true places. A window found
    // elsewhere from the end has no place to give it: the pager keeps to the count alone.
    const anchorTail = () => {
      const stretch = whole.value
      if (!stretch || !stretch.ends || counted.more || range.value) { // a range was asked for by its place
        return
      }
      if (countedFor.value !== countKey(stretch.domain, stretch.order) || JSON.stringify(stretch.domain) !== JSON.stringify(domain()) || stretch.order !== orderNow()) {
        return
      }
      const span = lengthOf(stretch)
      if (counted.count < span) {
        return
      }
      const oldBase = stretch.base
      const base = counted.count - span
      if (stretch.positioned && stretch.base === base && stretch.total === counted.count) {
        return
      }
      stretch.base = base
      stretch.total = counted.count
      stretch.positioned = true
      if (view.end) {
        view.end = base > 0
        view.offset = base > 0 ? base : 0
      } else if (base !== oldBase) {
        view.offset = Math.max(0, view.offset + base - oldBase)
      }
    }

    // How many there are, once their ids were asked for.
    const told = (stretch) => {
      if (stretch.positioned && stretch.ids && (counted.more || !stretch.more)) {
        countedFor.value = countKey(stretch.domain, stretch.order)
        show({ count: stretch.total, more: stretch.more })
      }
    }

    // Reads the records in sight that are not there yet.
    async function readMissing() {
      const stretch = whole.value
      const missing = missingAmong(rows.value)
      if (missing.length === 0) {
        return
      }
      const read = await attempt(() => Promise.all(missing.map((one) => need(one.stretch, one.from, one.to))).then(() => true))
      if (read && stretch && stretch === whole.value) {
        told(stretch)
      }
    }
    // The same where the person looks at another part of the list, which the address then says.
    async function fill() {
      if (data.loading) {
        return
      }
      if (whole.value && long.value) {
        clearTimeout(noting)
        noting = setTimeout(noteSpot, 400)
      }
      await readMissing()
    }

    // Puts records on the screen, those from the place `start` on; how many there are in all is said when it is known.
    const showFrom = (stretch, start, found) => {
      data.parts = [{ group: null, stretch }]
      attempt(() => countAfter(stretch.domain, start, found)).then((counts) => {
        if (counts) {
          countedFor.value = countKey(stretch.domain, stretch.order)
          if (!stretch.ids) {
            stretch.total = counted.count
          }
          readMissing() // a list a little longer than what was read is not scrolled, and would never ask for the rest
        }
      })
    }

    // The records asked for by their places. Which they are is asked for at once, where not all of them came: so that all that is
    // done with them is done with those and no other.
    const ranged = useRange({
      view, range, ask: live.ask, model, names, orderNow,
      show: (stretch, start, found) => {
        showFrom(stretch, start, found)
        if (found.records.length < lengthWanted(stretch)) {
          attempt(() => readIds(stretch)).then((ids) => {
            if (ids && stretch === whole.value) {
              told(stretch)
              readMissing()
            }
          })
        }
      },
    })

    function showEnd(where, order, tail) {
      const records = tail.records || []
      const count = records.length
      const wholeList = !tail.more
      const key = countKey(where, order)
      const known = wholeList || (countedFor.value === key && !counted.more && counted.count > count)
      const base = known ? (wholeList ? 0 : counted.count - count) : 0
      const total = known ? (wholeList ? count : counted.count) : count
      const stretch = newStretch({ domain: where, order, base, total, records, first: records[0]?.id || 0, positioned: known, ends: true, more: false, before: Boolean(tail.more) })
      data.parts = [{ group: null, stretch }]
      if (known) {
        countedFor.value = key
        show({ count: total, more: false })
        view.offset = base
        view.end = base > 0
        if (tail.more) { // refresh the count that was taken for another moment of the same search
          attempt(() => countRead(where, MOST)).then((found) => {
            const now = whole.value
            if (!found || !now || countKey(now.domain, now.order) !== key) {
              return
            }
            countedFor.value = key
            show(found)
            anchorTail()
          })
        }
      } else {
        attempt(() => countAfter(where, 0, { records, more: Boolean(tail.more) })).then((counts) => {
          if (counts) {
            countedFor.value = key
            anchorTail()
          }
        })
        view.offset = 1 // a page whose place is not known: the address keeps that it is the end
        view.end = true
      }
      view.top = 0
    }

    // The last page, asked for from the end (`last: true`), never counted to. How many stand before it is known
    // only when the whole count is, or when the page holds every record: otherwise the pager says no number.
    async function loadEnd(where, asking) {
      const order = orderNow()
      const tail = await live.ask(model, 'search', { domain: where, fields: names, limit: CHUNK, order, last: true })
      if (asking === latest) { // else the later look says what comes next
        showEnd(where, order, tail)
      }
      return true
    }

    // Back at a place deep in the list (243): the record that was on top is found again where it stands in the order, with a
    // few before it, and the rows above them are not skipped through to read them. Within the lines one scrolls through
    // they stand at their place in the whole list, which one can still scroll to the top of and pick all of; past them the
    // list starts at the record found, and nothing above it is counted however far down it is. Null when it is gone.
    async function loadAround(where, asking) {
      const order = orderNow()
      const ask = (side, limit) => live.ask(model, 'search', { domain: where, fields: names, limit, order, [side]: view.top })
      const [before, from] = await Promise.all([ask('until', CHUNK / 4), ask('from', CHUNK)])
      if (asking !== latest) {
        return true
      }
      if (from.records.length === 0) {
        return null
      }
      const records = [...before.records, ...from.records]
      const start = Math.max(0, view.offset - before.records.length)
      const pastScrolling = view.offset >= MOST
      const base = pastScrolling ? start : 0
      // With more after them it is long from the start, as it was when it was left, so that the place is scrolled to at once;
      // the count that follows says how long.
      const stretch = newStretch({
        domain: where, order, base, at: start - base, total: start + records.length + (from.more ? CHUNK : 0), records,
        first: pastScrolling ? records[0].id : 0, positioned: true, before: base > 0,
      })
      showFrom(stretch, start, { records, more: from.more })
      return true
    }

    // The records around the place in view; the others follow when one scrolls to them, and how many there are is
    // said when it is known. False when there are none so far down.
    async function loadFrom(where, asking) {
      if (range.value) {
        const { range: asked } = view
        const shown = await ranged.load(where, () => asking === latest)
        if (asking === latest && view.range !== asked) {
          keep('replace') // cut to the end: the address says what is shown
        }
        return shown
      }
      if (view.end && view.offset > 0) {
        return loadEnd(where, asking)
      }
      view.end = false
      if (view.top && view.offset > 0) {
        const around = await loadAround(where, asking)
        if (around !== null) {
          return around
        }
      }
      const wanted = Math.min(view.offset, MOST)
      if (wanted !== view.offset) {
        view.offset = wanted // a place past what one can scroll through is not counted to
      }
      const base = wanted - (wanted % MOST)
      const start = Math.min(MOST, Math.max(base, wanted - (CHUNK / 4)))
      const order = orderNow()
      const found = await live.ask(model, 'search', { domain: where, fields: names, limit: CHUNK, offset: start, order })
      if (asking !== latest) {
        return true
      }
      if (found.records.length === 0 && view.offset > 0) {
        return false
      }
      const stretch = newStretch({
        domain: where, order, base, total: start + found.records.length, at: start - base, records: found.records,
        first: base > 0 ? found.records[0]?.id || 0 : 0, positioned: true, before: base > 0,
      })
      showFrom(stretch, start, found)
      return true
    }

    async function toggleGroup(part) {
      if (!(await editing.leave())) {
        return
      }
      if (part.open) {
        groups.close(part)
      } else {
        await attempt(() => groups.open(part))
      }
      fill()
    }
    const moreGroups = (part) => attempt(() => groups.readMore(part))
    onBeforeUnmount(() => grouping.value && keepBoard(shownAt, { opened: groups.opened(), line: long.value ? spot.first : 0 }))

    // The groups to open again once they are read: those open now on a `quiet` look, or those that were when this same search was
    // left, with the line then in view; `shown`: how many of the outermost there are now, as many of which are read again.
    const openBefore = (searched, quiet) => {
      if (!grouping.value) {
        return null
      }
      if (quiet) {
        return { opened: groups.opened(), line: 0, shown: data.parts.filter((part) => part.group && part.group.depth === 0).length }
      }
      return shownAt ? null : keptBoard(searched)
    }
    async function loadGroups(where, asking, shown) {
      const { parts, cut } = await groups.read(where, [], 0, Math.max(GROUPS, shown))
      if (asking !== latest) {
        return
      }
      data.parts = parts
      show({ count: parts.reduce((sum, part) => sum + (part.group ? part.group.count : 0), 0), more: cut })
      if (cut || isMany(fields[grouping.value.field])) { // some are not read, or a record stands in several of them
        attempt(() => countRead(where)).then((found) => found && asking === latest && show(found))
      }
    }

    // What was picked, also in the list of before while the one that `asking` brought was read, stays picked only where it is in this one.
    async function dropGone(asking) {
      if (range.value && selected.size && whole.value) {
        await attempt(() => readIds(whole.value)) // looked for among all the range shows
        if (asking !== latest) {
          return
        }
      }
      const present = new Set(everyId())
      for (const id of [...selected]) {
        if (!present.has(id)) {
          selected.delete(id)
        }
      }
      fill()
    }

    // `quiet`: others saved something. What is picked, opened and in sight stays so, but not where the place in sight is no longer
    // there (`fromStart`).
    async function load(quiet = false, fromStart = false) {
      if (!(await editing.leave())) {
        return
      }
      live.begin()
      latest += 1
      moving += 1
      const asking = latest
      data.loading = !quiet
      if (!quiet) {
        scrolled.value = search.typing.words().length > 0 // what a new search finds comes in one row after another, once; not after every letter
        selected.clear()
      } else if (!fromStart && whole.value && long.value) {
        placeNow()
      }
      const where = domain()
      const searched = JSON.stringify([action.id, where, view.group, view.order])
      const kept = openBefore(searched, quiet)
      shownAt = searched
      await attempt(async () => {
        if (summed.length) { // not waited for: the totals of millions take longer than the records in sight
          if (!quiet) {
            putSums()
          }
          attempt(() => sumsOf(where)).then((totals) => totals && asking === latest && putSums(totals.groups[0]))
        }
        if (grouping.value) {
          await loadGroups(where, asking, (kept && kept.shown) || 0)
        } else if (!(await loadFrom(where, asking))) {
          view.offset = 0 // the place that was shown no longer exists
          view.top = 0
          view.end = false
          keep('replace')
          await load(quiet, true)
        }
      })
      if (kept && asking === latest) {
        await attempt(() => groups.reopen(kept.opened))
      }
      if (asking !== latest) {
        return // the later one says what comes next
      }
      Object.assign(data, { loading: false })
      if (!quiet || whole.value) {
        const line = whole.value ? view.offset - whole.value.base : 0
        await goTo(Math.max(0, Math.min(whole.value ? line : (kept && kept.line) || 0, lineCount(data.parts) - 1)))
      }
      await dropGone(asking)
    }
    watch(() => [counted.count, counted.more], anchorTail, { flush: 'sync' })
    search.follow(load, { busy: () => Boolean(editing.row.value || changing.value), records: everyRecord })
    // After a save the page is read again as the list reads it: the active filter, order and total
    // decide what stays in sight, not the row that was just typed in.
    editing.whenSaved(() => load(true))
    whenAtRest(fill)
    const countThem = async () => {
      const answered = await attempt(() => countAll().then(() => true))
      const stretch = whole.value
      if (answered && stretch) {
        countedFor.value = countKey(stretch.domain, stretch.order)
      }
      if (stretch && !stretch.positioned && stretch.ends) {
        anchorTail()
      } else if (stretch && stretch.positioned) {
        stretch.total = Math.max(counted.count, stretch.total)
      }
    }
    onBeforeUnmount(() => clearTimeout(noting))

    const sortable = (column) => column.field.sortable && !isMany(column.field)
    const sortedBy = (order = '') => order.split(', ')[0] // of an order by several fields, the one that is seen
    // Up, down, and back to the list's own order, which is left out where it would put the records as they stand already.
    const sortBy = (column) => {
      if (!sortable(column)) {
        return
      }
      const [up, down] = [column.name, `${column.name} desc`]
      const now = sortedBy(orderNow())
      const back = [up, down].includes(sortedBy(ownOrder)) ? up : ''
      search.orderBy(now === up ? down : now === down ? back : up)
    }
    const sortMark = (column) => ({ [column.name]: ' ▲', [`${column.name} desc`]: ' ▼' }[sortedBy(orderNow())] || '')
    // A phone has no headings to press: the same three steps are offered with its filters.
    const sorts = computed(() => columns.filter(sortable).map((column) => ({ name: column.name, label: column.label, mark: sortMark(column), run: () => sortBy(column) })))

    // The id of the record at a line of a stretch, when it is held or its ids are known.
    const recordIdAt = (stretch, at) => {
      const held = stretch.loaded.get(at)
      return held && !held.gone ? held.id : (stretch.ids && stretch.ids[at]) || 0
    }
    const firstIdOf = (stretch) => stretch.first || recordIdAt(stretch, 0)
    // Saves where a page turned by record stands when that is counted, and the record on top; an unknown
    // place keeps the end in the address, which finds it again.
    const rememberPage = (stretch, local) => {
      if (stretch.positioned) {
        view.offset = stretch.base + local
        view.top = recordIdAt(stretch, local)
        view.end = false
      } else {
        view.offset = 1
        view.top = 0
        view.end = true
      }
      keep()
    }

    // Turning a page by record: one begun later, or the list read anew, makes it pointless.
    const newTurn = () => {
      moving += 1
      const turn = { move: moving, asking: latest }
      live.begin()
      return turn
    }
    const isPast = (turn) => turn.move !== moving || turn.asking !== latest
    // Reads the ids of a list whose last or first record is not held; whether they came in time.
    const hasIds = async (stretch, turn) => Boolean(await attempt(() => readIds(stretch))) && !isPast(turn)
    // The records of the list before or after one of them (`where`), or null when they came too late.
    const askBeside = async (stretch, turn, order, where) => {
      const found = await attempt(() => live.ask(model, 'search', { domain: stretch.domain, fields: names, order, ...where }))
      return found && !isPast(turn) && stretch === whole.value ? found : null
    }
    // Shows a page turned to, with line `to` of it on top as far as it goes.
    const landOn = async (stretch, to, length) => {
      const local = Math.max(0, Math.min(to, length - 1))
      rememberPage(stretch, local)
      await goTo(local)
      fill()
    }

    // Nothing follows the `length` records held.
    const endsHere = (stretch, length) => {
      stretch.ends = true
      stretch.more = false
      if (stretch.positioned) {
        stretch.total = stretch.base + length
        show({ count: stretch.total, more: false })
      }
    }
    const lastIdOf = (stretch) => recordIdAt(stretch, lengthOf(stretch) - 1)
    // The records that follow the `length` ones held, in their place; `after`: whether there are more still.
    async function showAfter({ positioned, ...held }, { length, order, records, after }, to) {
      const base = positioned ? held.base + length : 0
      const upTo = base + records.length
      const total = positioned && after ? Math.max(held.total, upTo) : upTo
      const fresh = newStretch({ domain: held.domain, order, base, total, records, first: records[0].id, positioned, ends: !after, more: after, before: true })
      data.parts = [{ group: null, stretch: fresh }]
      if (positioned && (!after || (counted.more && total > counted.count))) {
        show({ count: total, more: after })
      }
      await landOn(fresh, positioned ? to - base : 0, lengthOf(fresh))
    }
    // The next page, found from the last record held (`from`): that record starts the page, so it is left out.
    async function turnForward(stretch, to) {
      const turn = newTurn()
      if (!lastIdOf(stretch)) {
        if (!(await hasIds(stretch, turn))) {
          return
        }
        const origin = stretch.positioned ? stretch.base : 0
        if (to < origin + lengthOf(stretch)) {
          await goTo(Math.max(0, to - origin))
          return
        }
      }
      const length = lengthOf(stretch)
      const anchor = lastIdOf(stretch)
      const order = orderNow()
      const found = anchor ? await askBeside(stretch, turn, order, { limit: CHUNK + 1, from: anchor }) : null
      if (!found) {
        return
      }
      const records = (found.records || []).filter((one, at) => at > 0 || one.id !== anchor)
      if (records.length) {
        await showAfter(stretch, { length, order, records, after: Boolean(found.more) }, to)
      } else {
        endsHere(stretch, length)
      }
    }

    // The page before, found from the first record held (`until`): earlier records are laid before the ones
    // held, keeping the place in sight, up to the stretch one can scroll through.
    async function turnBackward(stretch, to) {
      const turn = newTurn()
      const origin = stretch.positioned ? stretch.base : 0
      if (!firstIdOf(stretch) && !(await hasIds(stretch, turn))) {
        return
      }
      const until = firstIdOf(stretch)
      const order = orderNow()
      const found = until ? await askBeside(stretch, turn, order, { limit: CHUNK, until }) : null
      const records = (found && found.records) || []
      if (records.length === 0) {
        return
      }
      const count = records.length
      const oldLength = lengthOf(stretch)
      const length = Math.min(count + oldLength, MOST)
      const capped = count + oldLength > MOST
      const base = stretch.positioned ? Math.max(0, stretch.base - count) : 0
      const fresh = newStretch({
        domain: stretch.domain, order, base, total: stretch.positioned ? stretch.total : length, records, first: records[0].id,
        positioned: stretch.positioned, ends: !capped && stretch.ends, more: capped || stretch.more, before: Boolean(found.more),
      })
      for (const [at, record] of stretch.loaded) {
        if (at < oldLength && at + count < length) {
          fresh.loaded.set(at + count, record)
        }
      }
      data.parts = [{ group: null, stretch: fresh }]
      await landOn(fresh, to - origin + count, length)
    }

    // What of the list is in sight, and the arrows: a screen further, and past what one can scroll through.
    const positioned = computed(() => Boolean(whole.value && whole.value.positioned))
    const shown = computed(() => {
      const stretch = whole.value
      if (!stretch) {
        return { first: 0, last: 0 }
      }
      const length = lengthOf(stretch)
      if (!stretch.positioned) {
        const at = long.value ? spot.first : 0
        return { first: at, last: Math.min(at + (long.value ? spot.seen : length), length) }
      }
      const {base} = stretch
      if (range.value) {
        return { first: base, last: base + lengthWanted(stretch) }
      }
      return long.value ? { first: base + spot.first, last: Math.min(base + spot.first + spot.seen, base + length) } : { first: base, last: base + length }
    })
    const canPrev = computed(() => {
      const stretch = whole.value
      if (!stretch) {
        return false
      }
      if (long.value && spot.first > 0 && !range.value) {
        return true
      }
      return stretch.before || (stretch.positioned && stretch.base > 0)
    })
    const canNext = computed(() => {
      const stretch = whole.value
      if (!stretch) {
        return false
      }
      const length = lengthOf(stretch)
      if (long.value && spot.first + spot.seen < length && !range.value) {
        return true
      }
      if (stretch.positioned && countedFor.value === countKey(stretch.domain, stretch.order) && !counted.more) {
        return stretch.base + length < counted.count // the whole count is known: the exact end decides
      }
      if (stretch.ends) {
        return false
      }
      if (stretch.more) {
        return true
      }
      if (!stretch.positioned) {
        return false
      }
      return counted.more || counted.count > stretch.base + length
    })
    // The list by what the view now says of its places, as a step of its own in the address.
    const showPlaces = () => {
      keep()
      return load()
    }
    const choosePlaces = async (text) => {
      if (await editing.leave()) {
        const stretch = whole.value
        const isCounted = stretch && !counted.more && countedFor.value === countKey(stretch.domain, stretch.order)
        const asked = ranged.choose(text, isCounted ? counted.count : null)
        if (asked) {
          if (asked.isTooLong) {
            notify(tooLongText(), 'ok')
          }
          await showPlaces()
        }
      }
    }
    const leavePlaces = async () => {
      if (await editing.leave()) {
        ranged.leave()
        await showPlaces()
      }
    }
    // What the gear says it puts in a file while only some are shown.
    const idsShown = () => attempt(() => readIds(whole.value))
    const turn = async (by) => {
      const stretch = whole.value
      if (!stretch || (by > 0 ? !canNext.value : !canPrev.value)) {
        return
      }
      if (range.value) {
        if (await editing.leave()) {
          ranged.turn(by)
          await showPlaces()
        }
        return
      }
      const length = lengthOf(stretch)
      const origin = stretch.positioned ? stretch.base : 0
      const step = long.value ? spot.seen : CHUNK
      const at = long.value ? spot.first : 0
      const to = origin + at + (by * step)
      if (to >= origin && to < origin + length) {
        await goTo(to - stretch.base)
        return
      }
      if (by > 0) {
        await turnForward(stretch, to)
      } else {
        await turnBackward(stretch, to)
      }
    }
    // Scrolling up past the top of what is held goes on with those before, from the first record held.
    const wheeled = (event) => {
      const stretch = whole.value
      if (event.deltaY >= 0 || !stretch || range.value || !canPrev.value || (frame.value && frame.value.scrollTop > 0)) {
        return null
      }
      event.preventDefault()
      return turn(-1)
    }
    const toStart = async () => {
      if (!(await editing.leave())) {
        return
      }
      view.offset = 0
      view.top = 0
      view.end = false
      await load()
      keep('replace')
    }
    const toEnd = async () => {
      if (!(await editing.leave()) || grouping.value) {
        return
      }
      view.end = true
      view.offset = 1 // where it stands is learnt from the page that comes; the flag asks for the end
      view.top = 0
      await load()
      keep('replace')
    }
    const toggle = (id) => (selected.has(id) ? selected.delete(id) : selected.add(id))
    const picking = computed(() => selected.size > 0)
    const { hold, letGo, tookTap } = usePicking(toggle, picking)
    // Rows are dragged only where they stand in the order of that number: not in groups, nor sorted by another column.
    const grip = gripIn(everyColumn)
    const ordered = computed(() => Boolean(grip && may.write) && !grouping.value && [grip.name, ''].includes(sortedBy(orderNow())))
    const { move, back, keep: keepOrder } = useRowOrder({ stretch: () => whole.value, model, number: grip?.name, reload: () => load(true) })
    const picked = computed(() => [...selected])
    const allPicked = computed(() => Boolean(whole.value) && selected.size > 0 && selected.size >= lengthOf(whole.value))
    const toggleAll = async () => {
      if (allPicked.value) {
        selected.clear()
        return
      }
      const stretch = whole.value
      const ids = await attempt(() => readIds(stretch))
      if (ids && stretch === whole.value) {
        ids.forEach((id) => selected.add(id))
        told(stretch)
      }
    }
    const pickNone = () => selected.clear()
    const removeSelected = async () => {
      if (!(await sure(t('Delete {0} record(s)? This cannot be undone.', formatNumber(selected.size)), t('Delete'), true))) {
        return
      }
      const said = await attempt(() => api.model(model, 'unlink', { ids: [...selected] }))
      if (said && said.job) {
        openJob(said.job) // so many that they are removed in the background: gone already, and the window says how far it is
      }
      load()
    }
    // The view's own buttons (the <header> of the list, as in Odoo: methods of the model and kept actions, run on all the records
    // picked). They stand beside the title while records are picked, a kept action's also before, when it cannot be pressed
    // yet, and on a phone in the gear, which offers for them too: one value for many, archive, duplicate.
    const own = forPicked(screens.list, action.names)
    const inBar = computed(() => (device.phone ? [] : own.filter((node) => picking.value || serverActionOf(node.attrs))))
    const run = async (work) => {
      const done = await attempt(() => work([...selected]).then(() => true))
      return done ? load() : undefined
    }
    // The screen as it stands, for what a method or an action on the records picked opens next.
    const opening = (ids) => search.opening(ids.length === 1 ? ids[0] : 0, () => load())
    const askFor = async (node, ids, how) => {
      const [what, body] = askedByPress(node.attrs)
      const got = await attempt(() => api.model(model, what, { ...body, ids }))
      if (got) {
        await followAction(got.result, how)
      }
    }
    const pressOwn = async (node) => {
      if (await isAgreed(node.attrs)) {
        const ids = [...selected]
        await askFor(node, ids, opening(ids))
      }
    }
    // A button in the row of one record. What is typed in a row is saved first; what was done shows where the list stands.
    const pressRow = async (node, record) => {
      if (!(await editing.leave()) || !(await isAgreed(node.attrs))) {
        return
      }
      if (isDoing(node)) {
        await askFor(node, [record.id], search.opening(record.id, () => load(true)))
      } else {
        await noteSpot() // coming back finds the list where it stands now
        await search.openFrom(record.id, node.attrs.name)
      }
    }
    const put = (active) =>
      run(async (ids) => {
        const given = (value) => api.model(model, 'write', { ids, values: { active: value } })
        await given(active)
        offerUndo(t(active ? '{0} record(s) brought back' : '{0} record(s) archived', ids.length), () => given(!active).then(() => load()))
      })
    const duplicate = () => run((ids) => api.model(model, 'copy', { ids }).then((made) => notify(t('{0} record(s) duplicated', made.ids.length), 'ok')))
    const archivable = Boolean(fields.active) && fields.active.type === 'boolean' && may.write
    const acts = computed(() => [
      ...(device.phone ? own : []).map((node) => ({ label: node.attrs.string || node.attrs.name, run: () => pressOwn(node) })),
      ...(may.write ? [{ label: t('Change a field'), run: () => (changing.value = [...selected]) }] : []),
      ...(may.duplicate ? [{ label: t('Duplicate'), run: duplicate }] : []),
      ...(archivable ? [{ label: t('Archive'), run: () => put(false) }, { label: t('Unarchive'), run: () => put(true) }] : []),
      // The server actions offered for this model's lists, run on the records picked.
      ...boundTo(screens.actions, 'list').map((one) => ({ label: one.name, run: () => runServerAction(model, one.id, [...selected], opening([...selected])) })),
    ])
    const picks = computed(() => may.unlink || session.user.may_export || own.length > 0 || acts.value.length > 0) // whether there is anything to pick records for
    // A value changed from the table itself (its stars, its state): saved at once.
    const inPlace = changesInPlace()
    const change = async (record, column, value) => {
      const before = record[column.name]
      const values = { [column.name]: value }
      let clashed = false
      const save = () => attempt(async () => {
        try {
          await api.model(model, 'write', { ids: [record.id], values, was: valuesAsShown(values, { [column.name]: before }, fields) })
          return true
        } catch (problem) {
          if (problem.kind === 'ChangedMeanwhile') {
            clashed = true
          }
          throw problem
        }
      })
      if (!(await inPlace(record, column.name, value, save)) && clashed) {
        // asked once: what the server has of this record now, after the refusal
        const got = await attempt(() => api.model(model, 'read', { ids: [record.id], fields: names }))
        const fresh = got && got.records[0]
        if (fresh) {
          Object.assign(record, fresh)
        }
      }
    }
    const columnOf = (event) => Math.max(0, (event.target.closest('td') || { cellIndex: 1 }).cellIndex - 1)

    onMounted(() => load())
    // An action's help is a little HTML; only its words are shown.
    const helpText = computed(() => String(action.help || '').replace(/<[^>]*>/gu, ' ').replace(/\s+/gu, ' ').trim())
    return {
      t,
      ordered, move, back, keepOrder, helpText, scrolled, scrolledTo, columns, inTable, cells, nameCell, rowButtons, optional, own, inBar, pressOwn, pressRow, chosen, toggleColumn, isCellEmpty, view, data, facets: search.facets, counted, countThem, range, placesShown, choosePlaces, leavePlaces, idsShown, selected, picked, allPicked, may, staggerOf, currencyOf, digitsOfTotal, totalText, wordsOfTotal, widthOf, rows, grouping, whole, shown, positioned, canPrev, canNext, isNumber, cellLook, formatNumber,
      frame, long, widths, narrowest, tell, style, look, above, below, lineCount, MOST,
      picking, hold, letGo, tookTap, noMenu, sortable, sortBy, sortMark, turn, wheeled, toStart, toEnd, press, startNew, editing, typing: editing.row, place, toggle, toggleAll, removeSelected, toggleGroup, moreGroups, change, columnOf, changing, acts, picks, load, fields, lit: live.state.lit, device, card, sorts, pickNone,
    }
  },
}
</script>

<template>
  <div class="list-page">
    <ControlPanel :crumbs="crumbs" :picked="picked" :acts="acts" :sorts="sorts" :shown="range && counted.count ? {count: shown.last - shown.first, ids: idsShown} : null">
      <template #left>
        <span v-if="picking && device.phone" class="low-picked">
          <button class="btn icon" type="button" :aria-label="t('Pick none')" @click="pickNone">×</button><b>{{ formatNumber(selected.size) }}</b>
          <button v-if="!grouping" class="btn" type="button" @click="toggleAll">{{ allPicked ? t('None') : t('All') }}</button>
        </span>
        <span v-else-if="typing" class="row-acts">
          <button class="btn primary" type="button" :disabled="typing.busy" @click="editing.leave()">{{ t('Save') }}</button>
          <button class="btn" type="button" :disabled="typing.busy" @click="editing.discard()">{{ t('Discard') }}</button>
        </span>
        <button v-else-if="may.create" class="btn primary" type="button" @click="startNew()">{{ t('New') }}</button>
      </template>
      <template #after><button v-for="node in inBar" :key="own.indexOf(node)" class="btn own-act" type="button" :disabled="!picking" :title="node.attrs.help || null" @click="pressOwn(node)">{{ node.attrs.string || node.attrs.name }}</button><button v-if="may.unlink && selected.size" class="btn danger" type="button" @click="removeSelected">{{ t('Delete') }} ({{ formatNumber(selected.size) }})</button></template>
      <template #right>
        <span v-if="!grouping" class="pager">
          <span class="pager-text"><template v-if="positioned"><ListPlaces v-if="shown.last" :words="placesShown(shown.first, shown.last)" :chosen="Boolean(range)" @choose="choosePlaces" @leave="leavePlaces" /><template v-else>0-0</template> / </template><RecordCount :count="counted.count" :more="counted.more" :action="action" @all="countThem" /></span>
          <ListPages v-if="!device.phone" :short="Boolean(range)" :prev="canPrev" :next="canNext" @start="toStart" @turn="turn" @end="toEnd" />
        </span>
        <span v-else class="pager"><span class="pager-text"><RecordCount :count="counted.count" :more="counted.more" :action="action" @all="countThem" /></span></span>
      </template>
    </ControlPanel>
    <TileStrip :arch="screens.list" :names="action.names" />
    <ColumnsMenu :optional="optional" :chosen="chosen" @pick="toggleColumn" />
    <div ref="frame" :class="[device.phone ? 'sheet-cards' : 'sheet-table', {typing, long, scrolled}]" :style="style" @scroll.passive="scrolledTo" @pointerover="tell" @wheel="wheeled">
      <template v-if="device.phone">
        <ListCards :rows="rows" :card="card" :columns="columns" :buttons="rowButtons" :press="pressRow" :above="above" :below="below" :selected="selected" :lit="lit" :picks="picks" :picking="picking" :sums="counted.count ? data.sums : {}" :currencies="data.currencies" @open="(record) => tookTap(record.id) || press(record, 0)" @group="toggleGroup" @more="moreGroups" @pick="toggle" @hold="({id, press: down}) => hold(id, down)" @let-go="letGo" />
        <nav v-if="!grouping && (long || canPrev || canNext)" class="cards-pages" :aria-label="t('Pages')"><ListPages :short="Boolean(range)" :prev="canPrev" :next="canNext" @start="toStart" @turn="turn" @end="toEnd" /></nav>
      </template>
      <table v-else class="grid" :class="{picking, ordered, chosen: optional.length}" :aria-rowcount="lineCount(data.parts)" :style="long && widths ? {minWidth: `${narrowest}px`} : null">
        <colgroup v-if="long && widths"><col v-for="(width, at) in widths" :key="at" :style="width ? {width: `${width}px`} : null"></colgroup>
        <thead>
          <tr>
            <th class="check"><input v-if="picks && !grouping" type="checkbox" :checked="allPicked" :aria-label="t('Select all')" @change="toggleAll"></th>
            <template v-for="{key, column} in cells" :key="key"><FieldCard v-if="column" tag="th" :class="{num: isNumber(column.field), sortable: sortable(column), narrow: column.width}" :style="widthOf(column)" :field="column.field" :attrs="column.node.attrs" :model="action.res_model" @click="sortBy(column)">{{ column.label }}{{ sortMark(column) }}</FieldCard><th v-else class="row-act" /></template>
          </tr>
        </thead>
        <tbody>
          <RowEditor v-if="typing && !typing.record && place === 'top'" key="new" :editing="editing" :cells="cells" :fields="fields" :model="action.res_model" />
          <tr v-if="above" class="unseen" aria-hidden="true"><td :colspan="cells.length + 1" :style="{height: `${above}px`}" /></tr>
          <template v-for="(row, at) in rows" :key="row.key">
            <tr v-if="row.kind === 'group'" class="group-row" :style="{'--i': staggerOf(at)}" @click="toggleGroup(row.part)">
              <td class="check"><button class="group-fold" type="button" :aria-expanded="row.part.open" :aria-label="row.part.group.label" @click.stop="toggleGroup(row.part)">{{ row.part.open ? '▾' : '▸' }}</button></td>
              <td v-for="({key, column}, nth) in cells" :key="key" :class="{num: column && isNumber(column.field) && nth !== nameCell}">
                <template v-if="nth === nameCell"><span class="group-name" :style="{'--deep': row.part.group.depth}">{{ row.part.group.label }}</span> <span class="muted">({{ formatNumber(row.part.group.count) }})</span></template>
                <template v-else-if="column && typeof row.part.group.sums[column.name] === 'number'"><span class="total-words">{{ wordsOfTotal(column) }}</span> {{ totalText(row.part.group.sums[column.name], column, currencyOf(row.part.group.currencies[column.name])) }}</template>
              </td>
            </tr>
            <tr v-else-if="row.kind === 'rest'" class="more-row"><td class="check" /><td :colspan="cells.length"><button class="btn group-name quiet" type="button" :style="{'--deep': row.part.rest.depth}" @click="moreGroups(row.part)">{{ t('Show more groups') }}</button></td></tr>
            <tr v-else-if="row.kind === 'more'" class="more-row">
              <td class="check" /><td :colspan="cells.length" class="muted">{{ t('the first {0} of {1}', formatNumber(MOST), formatNumber(row.part.stretch.total)) }}</td>
            </tr>
            <tr v-else-if="!row.record" class="coming-row" aria-hidden="true"><td class="check" /><td v-for="{key, column} in cells" :key="key"><i v-if="column" /></td></tr>
            <tr v-else-if="row.record.gone" class="gone-row"><td class="check" /><td :colspan="cells.length" class="muted">{{ t('This record is no longer here.') }}</td></tr>
            <RowEditor v-else-if="typing && typing.record && typing.id === row.record.id" :editing="editing" :cells="cells" :fields="fields" :model="action.res_model" />
            <tr v-else class="record-row" :class="{picked: selected.has(row.record.id), lit: lit.has(row.record.id)}" :style="{'--i': staggerOf(at)}" @click="tookTap(row.record.id) || press(row.record, columnOf($event))" @pointerdown="picks && hold(row.record.id, $event)" @pointerup="letGo" @pointercancel="letGo" @pointerleave="letGo" @contextmenu="noMenu">
              <td class="check" @click.stop="picks && $event.target === $event.currentTarget && toggle(row.record.id)"><RowGrip v-if="ordered" @move="move(row.record, $event)" @keep="keepOrder" @back="back" /><input v-if="picks" type="checkbox" :checked="selected.has(row.record.id)" :aria-label="t('Select')" @change="toggle(row.record.id)"></td>
              <template v-for="{key, column, buttons} in cells" :key="key">
                <td v-if="column" :class="cellLook(column.field)" :style="widthOf(column)">
                  <div v-if="!isCellEmpty(column, row.record)" class="one-line"><FieldValue :field="column.field" :attrs="column.node.attrs" :value="row.record[column.name]" :record="row.record" :may="may.write" @edit="change(row.record, column, $event)" /></div>
                </td>
                <td v-else class="row-act" @click.stop><RowButtons :buttons="buttons" :values="row.record" :press="(node) => pressRow(node, row.record)" /></td>
              </template>
            </tr>
          </template>
          <tr v-if="below" class="unseen" aria-hidden="true"><td :colspan="cells.length + 1" :style="{height: `${below}px`}" /></tr>
          <RowEditor v-if="typing && !typing.record && place !== 'top'" key="new" :editing="editing" :cells="cells" :fields="fields" :model="action.res_model" />
        </tbody>
        <tfoot v-if="Object.keys(data.sums).length && counted.count">
          <tr>
            <td />
            <td v-for="{key, column} in cells" :key="key" :class="{num: column && isNumber(column.field)}"><template v-if="column && typeof data.sums[column.name] === 'number'"><span class="total-words">{{ wordsOfTotal(column) }}</span> <CountUp :value="data.sums[column.name]" :show="(n) => totalText(n, column, currencyOf(data.currencies[column.name]))" :digits="digitsOfTotal(column, currencyOf(data.currencies[column.name]))" arrive :place="`sum/${action.id}/${column.name}`" /></template></td>
          </tr>
        </tfoot>
      </table>
      <div v-if="!data.loading && !typing && counted.count === 0" class="empty in-table">
        <div v-if="action.help && !facets.length">{{ helpText }}</div>
        <div v-else>{{ t('No records match.') }}</div>
      </div>
    </div>
    <RowSheet v-if="typing && device.phone" :key="typing.id" :editing="editing" :columns="columns" :fields="fields" :model="action.res_model" />
    <ChangeMany v-if="changing" :model="action.res_model" :fields="fields" :ids="changing" @close="changing = null" @done="load()" />
  </div>
</template>
