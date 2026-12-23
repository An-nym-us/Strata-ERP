<script>
// A model's records as a table, drawn from its list view: grouping, sorting, and as many lines as there
// are to scroll through. However many records there are, only those in sight are asked for and drawn
// (longlist.js, scrolling.js).
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from 'vue'

import { api, session } from '../server/api.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { useCount } from '../search/counting.js'
import { and, inGroup } from '../shared/domain.js'
import { device } from '../shared/device.js'
import { defaultsOf } from '../forms/editing.js'
import { digitsOf, formatValue, isMany, isNumber } from '../shared/format.js'
import { CHUNK, MOST, lengthOf, lineCount, linesBetween, missingAmong, newStretch, recordsHeld, stretchReader } from './longlist.js'
import { phoneColumns } from './phone-columns.js'
import { usePicking } from './picking.js'
import { openJob } from '../jobs/jobs.js'
import { formatNumber } from '../server/moments.js'
import { staggerOf } from '../shared/motion.js'
import { useRowEditing } from './rowediting.js'
import { useScrolling } from './scrolling.js'
import { useSearch } from '../search/search.js'
import { attempt, notify, offerUndo, sure } from '../shared/store.js'
import { boundTo, runServerAction } from '../shared/actions.js'
import { valuesAsShown } from '../shared/shown-values.js'
import { t } from '../shared/texts.js'
import { columnNames, listColumns, offered, rowNames } from '../views/views.js'
import { formatGroup } from '../shared/words.js'

export default {
  name: 'ListView',
  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },
  setup(props) {
    const fields = props.screens.fields
    const model = props.action.res_model
    useDebugScreen({
      model,
      viewType: props.kind || 'list',
      viewId: props.screens.ids?.[props.kind || 'list'] || 0,
      actionId: Number(props.action.id) || 0,
      fields,
    })
    const columns = listColumns(props.screens.list, fields)
    // On a phone the list shows the record's name and at most three more columns; "All columns" shows the full table.
    const allColumns = ref(false)
    const shownColumns = computed(() => (device.phone && !allColumns.value ? phoneColumns(columns) : columns))
    const search = useSearch(props, (quiet) => load(quiet), { busy: () => Boolean(editing.row.value || changing.value), records: () => everyRecord() })
    const { view, domain, grouping, keep, open, live } = search
    const { counted, after: countAfter, show, all: countAll, read: countRead } = useCount(live.ask, model)
    // `parts`: the table cut where its groups begin, or the one part that has no group (longlist.js).
    const data = reactive({ parts: [], sums: {}, loading: true })
    const whole = computed(() => (data.parts.length && !data.parts[0].group ? data.parts[0].stretch : null)) // the records, when nothing is grouped
    const selected = reactive(new Set())
    const may = offered(props.screens.list, props.screens.may) // what the user may do here and the list offers: no button for the rest

    const summed = columns.filter((column) => column.sum && isNumber(column.field))
    const sumsOf = (where, groupby) => live.ask(model, 'read_group', { domain: where, groupby, aggregates: [...(groupby.length ? ['__count'] : []), ...summed.map((column) => `${column.name}:sum`)] })

    // A list that is typed in where it stands: "bottom" or "top" is where a new row goes.
    const place = may.write || may.create ? (props.screens.list && props.screens.list.attrs.editable) || '' : ''
    const names = place ? rowNames(props.screens.list, fields) : columnNames(columns)
    const { readIds, need } = stretchReader(live.ask, model, names)
    const opened = () => data.parts.filter((part) => part.stretch).map((part) => part.stretch)
    const everyRecord = () => opened().flatMap((stretch) => [...recordsHeld(stretch), undefined])
    const everyId = () => opened().flatMap((stretch) => stretch.ids || recordsHeld(stretch).filter((one) => one && !one.gone).map((one) => one.id))
    const editing = useRowEditing({
      model,
      fields,
      names,
      arch: props.screens.list,
      defaults: defaultsOf(props.action),
      records: everyRecord,
      // After a save the page is read again as the list reads it: the active filter, order and total
      // decide what stays in sight, not the row that was just typed in.
      saved: () => load(true),
    })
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
    const putSums = (row = []) => (data.sums = Object.fromEntries(summed.map((column, at) => [column.name, row[at]])))

    // Looking through millions takes a while, and a person may ask for something else meanwhile: what `asking`
    // brings is shown only when it was the last thing asked for.
    let latest = 0
    let moving = 0 // a page turned by record; a newer look or turn says what comes next
    const countedFor = ref(null) // the domain and order `counted` answers for: never another search's number
    const countKey = (domain, order) => JSON.stringify([domain || [], order || null])

    // The last page, asked for from the end (`last: true`), never counted to. How many stand before it is known
    // only when the whole count is, or when the page holds every record: otherwise the pager says no number.
    async function loadEnd(where, asking) {
      const order = view.order || undefined
      const tail = await live.ask(model, 'search', { domain: where, fields: names, limit: CHUNK, order, last: true })
      if (asking !== latest) {
        return true // the later look says what comes next
      }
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
      return true
    }

    // The records around the place in view; the others follow when one scrolls to them, and how many there are is
    // said when it is known. False when there are none so far down.
    async function loadFrom(where, asking) {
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
      const start = Math.min(MOST, Math.max(base, wanted - CHUNK / 4))
      const order = view.order || undefined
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
      data.parts = [{ group: null, stretch }]
      attempt(() => countAfter(where, start, found)).then((counts) => {
        if (counts) {
          countedFor.value = countKey(stretch.domain, stretch.order)
          if (!stretch.ids) {
            stretch.total = counted.count
          }
        }
      })
      return true
    }

    // Back at a place deep in the list (243): the record that was on top is found again where it stands in the order, with a
    // few before it, and the rows above them are not skipped through to read them. Within the lines one scrolls through
    // they stand at their place in the whole list, which one can still scroll to the top of and pick all of; past them the
    // list starts at the record found, and nothing above it is counted however far down it is. Null when it is gone.
    async function loadAround(where, asking) {
      const order = view.order || undefined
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
      data.parts = [{ group: null, stretch }]
      attempt(() => countAfter(where, start, { records, more: from.more })).then((counts) => {
        if (counts) {
          countedFor.value = countKey(stretch.domain, stretch.order)
          if (!stretch.ids) {
            stretch.total = counted.count
          }
        }
      })
      return true
    }

    // `quiet`: others saved something. What is picked, opened and in sight stays so.
    async function load(quiet = false) {
      if (!(await editing.leave())) {
        return
      }
      live.begin()
      latest += 1
      moving += 1
      const asking = latest
      const stillOpen = quiet ? data.parts.filter((part) => part.group && part.stretch).map((part) => JSON.stringify(part.group.value)) : []
      data.loading = !quiet
      if (!quiet) {
        scrolled.value = false // what a new search finds comes in one row after another, once
        selected.clear()
      } else if (whole.value && long.value) {
        placeNow()
      }
      await attempt(async () => {
        const where = domain()
        if (summed.length) { // not waited for: the totals of millions take longer than the records in sight
          if (!quiet) {
            putSums()
          }
          attempt(() => sumsOf(where, [])).then((totals) => totals && asking === latest && putSums(totals.groups[0]))
        }
        if (grouping.value) {
          const got = await sumsOf(where, [grouping.value.field + (grouping.value.by ? `:${grouping.value.by}` : '')])
          if (asking !== latest) {
            return
          }
          data.parts = got.groups.map((row) => ({
            group: {
              value: Array.isArray(row[0]) ? row[0][0] : row[0],
              label: formatGroup(row[0], fields[grouping.value.field], grouping.value.by) || t('None'),
              count: row[1],
              sums: Object.fromEntries(summed.map((column, at) => [column.name, row[2 + at]])),
            },
            stretch: null,
          }))
          show({ count: data.parts.reduce((sum, part) => sum + part.group.count, 0), more: false })
        } else if (!(await loadFrom(where, asking))) {
          view.offset = 0 // the place that was shown no longer exists
          view.top = 0
          view.end = false
          keep('replace')
          await load(quiet)
        }
      })
      await Promise.all(data.parts.filter((part) => part.group && stillOpen.includes(JSON.stringify(part.group.value))).map(toggleGroup))
      if (asking !== latest) {
        return // the later one says what comes next
      }
      data.loading = false
      if (!quiet || whole.value) {
        const line = whole.value ? view.offset - whole.value.base : 0
        await goTo(whole.value ? Math.max(0, Math.min(line, Math.max(0, lineCount(data.parts) - 1))) : 0)
      }
      if (quiet) {
        const present = new Set(everyId())
        for (const id of [...selected]) {
          if (!present.has(id)) {
            selected.delete(id)
          }
        }
      }
      fill()
    }

    async function toggleGroup(part) {
      if (!(await editing.leave())) {
        return
      }
      if (part.stretch) {
        part.stretch = null
        return
      }
      const where = and(domain(), inGroup(grouping.value.field, part.group.value, grouping.value.by, fields[grouping.value.field].type))
      await attempt(async () => {
        const found = await live.ask(model, 'search', { domain: where, fields: names, limit: CHUNK, order: view.order || undefined })
        part.stretch = newStretch({ domain: where, order: view.order || undefined, total: Math.max(part.group.count, found.records.length), records: found.records })
      })
      fill()
    }

    // What is drawn, and reading what of it is not here yet.
    const { frame, place: spot, long, widths, narrowest, tell, drawn, style, look, goTo, above, below, refit } = useScrolling({ count: () => lineCount(data.parts), rested: () => fill() })
    // The columns shown changed (a phone, the switch): what was measured for the old ones is measured again.
    watch([() => device.phone, allColumns], async () => {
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
    async function fill() {
      if (data.loading) {
        return
      }
      const stretch = whole.value
      if (stretch && long.value) {
        clearTimeout(noting)
        noting = setTimeout(noteSpot, 400)
      }
      const missing = missingAmong(rows.value)
      if (missing.length === 0) {
        return
      }
      const read = await attempt(() => Promise.all(missing.map((one) => need(one.stretch, one.from, one.to))).then(() => true))
      if (read && stretch && stretch === whole.value) {
        told(stretch)
      }
    }
    // How many there are, once their ids were asked for.
    const told = (stretch) => {
      if (stretch.positioned && stretch.ids && (counted.more || !stretch.more)) {
        countedFor.value = countKey(stretch.domain, stretch.order)
        show({ count: stretch.total, more: stretch.more })
      }
    }
    // Once the whole count is known, a window that ends with the search gets its true places. A window found
    // elsewhere from the end has no place to give it: the pager keeps to the count alone.
    const anchorTail = () => {
      const stretch = whole.value
      if (!stretch || !stretch.ends || counted.more) {
        return
      }
      if (countedFor.value !== countKey(stretch.domain, stretch.order) || JSON.stringify(stretch.domain) !== JSON.stringify(domain()) || stretch.order !== (view.order || undefined)) {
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
    watch(() => [counted.count, counted.more], anchorTail, { flush: 'sync' })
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
    const sortBy = (column) => {
      if (!sortable(column)) {
        return
      }
      view.order = view.order === column.name ? `${column.name} desc` : view.order === `${column.name} desc` ? '' : column.name
      view.offset = 0
      view.top = 0
      view.end = false
      keep()
      load()
    }
    const sortMark = (column) => (view.order === column.name ? ' ▲' : view.order === `${column.name} desc` ? ' ▼' : '')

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

    // The next page, found from the last record held (`from`): that record starts the page, so it is left out.
    async function turnForward(stretch, to) {
      const move = ++moving
      const asking = latest
      live.begin()
      let length = lengthOf(stretch)
      let anchor = recordIdAt(stretch, length - 1)
      if (!anchor) {
        const ids = await attempt(() => readIds(stretch))
        if (!ids || move !== moving || asking !== latest) {
          return
        }
        length = lengthOf(stretch)
        const origin = stretch.positioned ? stretch.base : 0
        if (to < origin + length) {
          await goTo(Math.max(0, to - origin))
          return
        }
        anchor = recordIdAt(stretch, length - 1)
      }
      if (!anchor) {
        return
      }
      const order = view.order || undefined
      const found = await attempt(() => live.ask(model, 'search', { domain: stretch.domain, fields: names, limit: CHUNK + 1, order, from: anchor }))
      if (!found || move !== moving || asking !== latest || stretch !== whole.value) {
        return
      }
      const fetched = found.records || []
      const records = fetched[0] && fetched[0].id === anchor ? fetched.slice(1) : fetched
      if (records.length === 0) {
        stretch.ends = true
        stretch.more = false
        if (stretch.positioned) {
          stretch.total = stretch.base + length
          show({ count: stretch.total, more: false })
        }
        return
      }
      const after = Boolean(found.more)
      const base = stretch.positioned ? stretch.base + length : 0
      const total = stretch.positioned ? (after ? Math.max(stretch.total, base + records.length) : base + records.length) : records.length
      const fresh = newStretch({
        domain: stretch.domain, order, base, total, records, first: records[0].id,
        positioned: stretch.positioned, ends: !after, more: after, before: true,
      })
      data.parts = [{ group: null, stretch: fresh }]
      if (fresh.positioned && (!after || (counted.more && total > counted.count))) {
        show({ count: total, more: after })
      }
      const local = fresh.positioned ? Math.max(0, Math.min(to - fresh.base, Math.max(0, lengthOf(fresh) - 1))) : 0
      rememberPage(fresh, local)
      await goTo(local)
      fill()
    }

    // The page before, found from the first record held (`until`): earlier records are laid before the ones
    // held, keeping the place in sight, up to the stretch one can scroll through.
    async function turnBackward(stretch, to) {
      const move = ++moving
      const asking = latest
      const origin = stretch.positioned ? stretch.base : 0
      live.begin()
      let anchor = firstIdOf(stretch)
      if (!anchor) {
        const ids = await attempt(() => readIds(stretch))
        if (!ids || move !== moving || asking !== latest) {
          return
        }
        anchor = firstIdOf(stretch)
      }
      if (!anchor) {
        return
      }
      const order = view.order || undefined
      const found = await attempt(() => live.ask(model, 'search', { domain: stretch.domain, fields: names, limit: CHUNK, order, until: anchor }))
      if (!found || move !== moving || asking !== latest || stretch !== whole.value) {
        return
      }
      const records = found.records || []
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
        positioned: stretch.positioned, ends: capped ? false : stretch.ends, more: capped ? true : stretch.more, before: Boolean(found.more),
      })
      for (const [at, record] of stretch.loaded) {
        if (at < oldLength && at + count < length) {
          fresh.loaded.set(at + count, record)
        }
      }
      data.parts = [{ group: null, stretch: fresh }]
      const local = Math.max(0, Math.min(to - origin + count, Math.max(0, length - 1)))
      rememberPage(fresh, local)
      await goTo(local)
      fill()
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
      const base = stretch.base
      return long.value ? { first: base + spot.first, last: Math.min(base + spot.first + spot.seen, base + length) } : { first: base, last: base + length }
    })
    const canPrev = computed(() => {
      const stretch = whole.value
      if (!stretch) {
        return false
      }
      if (long.value && spot.first > 0) {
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
      if (long.value && spot.first + spot.seen < length) {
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
    const turn = async (by) => {
      const stretch = whole.value
      if (!stretch || (by > 0 ? !canNext.value : !canPrev.value)) {
        return
      }
      const length = lengthOf(stretch)
      const origin = stretch.positioned ? stretch.base : 0
      const step = long.value ? spot.seen : CHUNK
      const at = long.value ? spot.first : 0
      const to = origin + at + by * step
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
      if (event.deltaY >= 0 || !stretch || !canPrev.value) {
        return
      }
      if (frame.value && frame.value.scrollTop > 0) {
        return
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
    const { hold, letGo, tookTap, noMenu } = usePicking(toggle, picking)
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
    // What the gear offers for the records picked: the view's own buttons (the <header> of the list,
    // as in Odoo: methods of the model, run on all of them), one value for many, archive, duplicate.
    const changing = ref(null) // the records whose value is being changed together
    const header = props.screens.list && props.screens.list.children.find((node) => node.tag === 'header')
    const own = (header ? header.children : []).filter((node) => node.tag === 'button' && node.attrs.type === 'object')
    const run = async (work) => {
      const done = await attempt(() => work([...selected]).then(() => true))
      return done ? load() : undefined
    }
    const pressOwn = async (node) => (node.attrs.confirm && !(await sure(node.attrs.confirm, node.attrs.string || t('Go on'))) ? undefined : run((ids) => api.model(model, `call/${encodeURIComponent(node.attrs.name)}`, { ids })))
    const put = (active) =>
      run(async (ids) => {
        const given = (value) => api.model(model, 'write', { ids, values: { active: value } })
        await given(active)
        offerUndo(t(active ? '{0} record(s) brought back' : '{0} record(s) archived', ids.length), () => given(!active).then(() => load()))
      })
    const duplicate = () => run((ids) => api.model(model, 'copy', { ids }).then((made) => notify(t('{0} record(s) duplicated', made.ids.length), 'ok')))
    const archivable = Boolean(fields.active) && fields.active.type === 'boolean' && may.write
    const acts = computed(() => [
      ...own.map((node) => ({ label: node.attrs.string || node.attrs.name, run: () => pressOwn(node) })),
      ...(may.write ? [{ label: t('Change a field'), run: () => (changing.value = [...selected]) }] : []),
      ...(may.create ? [{ label: t('Duplicate'), run: duplicate }] : []),
      ...(archivable ? [{ label: t('Archive'), run: () => put(false) }, { label: t('Unarchive'), run: () => put(true) }] : []),
      // The server actions offered for this model's lists, run on the records picked.
      ...boundTo(props.screens.actions, 'list').map((one) => ({ label: one.name, run: () => runServerAction(model, one.id, [...selected], { reload: load }) })),
    ])
    const picks = computed(() => may.unlink || session.user.may_export || acts.value.length > 0) // whether there is anything to pick records for
    // A value changed from the table itself (its stars, its state): saved at once.
    const change = async (record, column, value) => {
      const before = record[column.name]
      record[column.name] = value
      const values = { [column.name]: value }
      let clashed = false
      const done = await attempt(async () => {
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
      if (!done) {
        record[column.name] = before
        if (clashed) {
          // asked once: what the server has of this record now, after the refusal
          const got = await attempt(() => api.model(model, 'read', { ids: [record.id], fields: names }))
          const fresh = got && got.records[0]
          if (fresh) {
            Object.assign(record, fresh)
          }
        }
      }
    }
    const columnOf = (event) => Math.max(0, (event.target.closest('td') || { cellIndex: 1 }).cellIndex - 1)
    const number = (value, column) => (value === null || value === undefined ? '' : formatValue(value, column.field))

    onMounted(() => load())
    return {
      scrolled, scrolledTo, columns, view, data, counted, countThem, selected, picked, allPicked, may, staggerOf, digitsOf, rows, grouping, whole, shown, positioned, canPrev, canNext, isNumber, formatNumber,
      frame, long, widths, narrowest, tell, style, look, above, below, lineCount, MOST,
      picking, hold, letGo, tookTap, noMenu, sortable, sortBy, sortMark, turn, wheeled, toStart, toEnd, press, startNew, editing, typing: editing.row, place, toggle, toggleAll, removeSelected, toggleGroup, change, number, columnOf, changing, acts, picks, load, fields, lit: live.state.lit, device, allColumns, shownColumns,
    }
  },
  computed: {
    // An action's help is a little HTML; only its words are shown.
    helpText() {
      return String(this.action.help || '').replace(/<[^>]*>/g, ' ').replace(/\s+/g, ' ').trim()
    },
  },
}
</script>

<template>
<div class="list-page">
  <control-panel :crumbs="crumbs" :picked="picked" :acts="acts">
    <template #left>
      <span v-if="typing" class="row-acts">
        <button class="btn primary" :disabled="typing.busy" @click="editing.leave()">{{ t('Save') }}</button>
        <button class="btn" :disabled="typing.busy" @click="editing.discard()">{{ t('Discard') }}</button>
      </span>
      <button v-else-if="may.create" class="btn primary" @click="startNew()">{{ t('New') }}</button>
    </template>
    <template #after><button v-if="may.unlink && selected.size" class="btn danger" @click="removeSelected">{{ t('Delete') }} ({{ formatNumber(selected.size) }})</button></template>
    <template #right>
      <button v-if="device.phone" class="btn phone-columns" type="button" :aria-pressed="allColumns" @click="allColumns = !allColumns">{{ t('All columns') }}</button>
      <span v-if="!grouping" class="pager">
        <span class="pager-text"><template v-if="positioned">{{ shown.last ? formatNumber(shown.first + 1) : 0 }}-{{ formatNumber(shown.last) }} / </template><record-count :count="counted.count" :more="counted.more" :action="action" @all="countThem"></record-count></span>
        <button class="btn icon" @click="toStart()" aria-label="To the start" :title="t('To the start')">⇤</button>
        <button class="btn icon" :disabled="!canPrev" @click="turn(-1)" aria-label="Previous page">‹</button>
        <button class="btn icon" :disabled="!canNext" @click="turn(1)" aria-label="Next page">›</button>
        <button class="btn icon" @click="toEnd()" aria-label="To the end" :title="t('To the end')">⇥</button>
      </span>
      <span v-else class="pager"><span class="pager-text"><record-count :count="counted.count" :action="action"></record-count></span></span>
    </template>
  </control-panel>
  <tile-strip :arch="screens.list" :names="action.names"></tile-strip>
  <div ref="frame" class="sheet-table" :class="{ typing, long, scrolled }" :style="style" @scroll.passive="scrolledTo" @pointerover="tell" @wheel="wheeled">
    <table class="grid" :class="{ picking }" :aria-rowcount="lineCount(data.parts)" :style="long && widths ? { minWidth: `${narrowest}px` } : null">
      <colgroup v-if="long && widths"><col v-for="(width, at) in widths" :key="at" :style="width ? { width: `${width}px` } : null"></colgroup>
      <thead>
        <tr>
          <th class="check"><input v-if="picks && !grouping" type="checkbox" :checked="allPicked" @change="toggleAll" aria-label="Select all"></th>
          <field-card v-for="column in shownColumns" :key="column.name" tag="th" :class="{ num: isNumber(column.field), sortable: sortable(column) }" :field="column.field" :attrs="column.node.attrs" :model="action.res_model" @click="sortBy(column)">{{ column.label }}{{ sortMark(column) }}</field-card>
        </tr>
      </thead>
      <tbody>
        <row-editor v-if="typing && !typing.record && place === 'top'" key="new" :editing="editing" :columns="shownColumns" :fields="fields" :model="action.res_model"></row-editor>
        <tr v-if="above" class="unseen" aria-hidden="true"><td :colspan="shownColumns.length + 1" :style="{ height: `${above}px` }"></td></tr>
        <template v-for="(row, at) in rows" :key="row.key">
          <tr v-if="row.kind === 'group'" class="group-row" :style="{ '--i': staggerOf(at) }" @click="toggleGroup(row.part)">
            <td class="check">{{ row.part.stretch ? '▾' : '▸' }}</td>
            <td v-for="(column, at) in shownColumns" :key="column.name" :class="{ num: isNumber(column.field) && at > 0 }">
              <template v-if="at === 0">{{ row.part.group.label }} <span class="muted">({{ formatNumber(row.part.group.count) }})</span></template>
              <template v-else-if="column.name in row.part.group.sums">{{ number(row.part.group.sums[column.name], column) }}</template>
            </td>
          </tr>
          <tr v-else-if="row.kind === 'more'" class="more-row">
            <td class="check"></td><td :colspan="shownColumns.length" class="muted">{{ t('the first {0} of {1}', formatNumber(MOST), formatNumber(row.part.stretch.total)) }}</td>
          </tr>
          <tr v-else-if="!row.record" class="coming-row" aria-hidden="true"><td class="check"></td><td v-for="column in shownColumns" :key="column.name"><i></i></td></tr>
          <tr v-else-if="row.record.gone" class="gone-row"><td class="check"></td><td :colspan="shownColumns.length" class="muted">{{ t('This record is no longer here.') }}</td></tr>
          <row-editor v-else-if="typing && typing.record && typing.id === row.record.id" :editing="editing" :columns="shownColumns" :fields="fields" :model="action.res_model"></row-editor>
          <tr v-else class="record-row" :class="{ picked: selected.has(row.record.id), lit: lit.has(row.record.id) }" :style="{ '--i': staggerOf(at) }" @click="tookTap(row.record.id) || press(row.record, columnOf($event))" @pointerdown="picks && hold(row.record.id, $event)" @pointerup="letGo" @pointercancel="letGo" @pointerleave="letGo" @contextmenu="noMenu">
            <td class="check" @click.stop="picks && $event.target === $event.currentTarget && toggle(row.record.id)"><input v-if="picks" type="checkbox" :checked="selected.has(row.record.id)" @change="toggle(row.record.id)" aria-label="Select"></td>
            <td v-for="column in shownColumns" :key="column.name" :class="{ num: isNumber(column.field) }">
              <field-value :field="column.field" :attrs="column.node.attrs" :value="row.record[column.name]" :record="row.record" :may="may.write" @change="change(row.record, column, $event)"></field-value>
            </td>
          </tr>
        </template>
        <tr v-if="below" class="unseen" aria-hidden="true"><td :colspan="shownColumns.length + 1" :style="{ height: `${below}px` }"></td></tr>
        <row-editor v-if="typing && !typing.record && place !== 'top'" key="new" :editing="editing" :columns="shownColumns" :fields="fields" :model="action.res_model"></row-editor>
      </tbody>
      <tfoot v-if="Object.keys(data.sums).length && counted.count">
        <tr>
          <td></td>
          <td v-for="column in shownColumns" :key="column.name" :class="{ num: isNumber(column.field) }" :title="column.sum"><count-up v-if="typeof data.sums[column.name] === 'number'" :value="data.sums[column.name]" :show="(n) => number(n, column)" :digits="digitsOf(column.field)" arrive :place="'sum/' + action.id + '/' + column.name"></count-up></td>
        </tr>
      </tfoot>
    </table>
    <div v-if="!data.loading && !typing && counted.count === 0" class="empty in-table">
      <div v-if="action.help && !view.text && !view.filters.length" v-text="helpText"></div>
      <div v-else>{{ t('No records match.') }}</div>
    </div>
  </div>
  <change-many v-if="changing" :model="action.res_model" :fields="fields" :ids="changing" @close="changing = null" @done="load()"></change-many>
</div>
</template>
