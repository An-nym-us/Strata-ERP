<script>
// A model's records as bars along a line of time, drawn from its gantt view, in rows by any field
// (people, projects, stages). A bar is dragged to another time or another row, or longer by its
// ends, and what waits for it slides along (bar-moves.js); arrows show what waits for what. What is late, what that pushes
// back and when each project ends stands on the chart and in a strip above it (plan-reader.js), and so does what was planned
// first. From a year down to single minutes.
import { computed, onBeforeUnmount, onMounted, provide, reactive, ref, watch } from 'vue'

import { useDebugScreen } from '../debug/debug-screen.js'
import { dragFrom } from '../shared/drag.js'
import { formatNumber } from '../server/moments.js'
import { nameOf } from '../shared/store.js'
import { t } from '../shared/texts.js'
import GanttBar, { besideOf } from './GanttBar.vue'
import { useBarMoves } from './bar-moves.js'
import { rowChange } from './changes.js'
import { useLinks } from './gantt-links.js'
import { isDone } from './plan.js'
import { usePlan } from './plan-reader.js'
import { DAY, HOUR, SCALES, dayOf, divisions, faceFrom, firstTimesOf, firstWeekday, ganttRows, namedEvery, scrolledTo, snapAt, spanText } from './timeline.js'
import { useTimes } from './times.js'
import { formatGroup } from '../shared/words.js'
import { givenForLife } from '../shared/for-life.js'
import ControlPanel from '../search/ControlPanel.vue'
import FieldMenu from '../charts/FieldMenu.vue'
import GanttArrows from './GanttArrows.vue'
import GanttCard from './GanttCard.vue'
import GanttEnds from './GanttEnds.vue'
import GanttStrip from './GanttStrip.vue'
import RecordCount from '../search/RecordCount.vue'
import RecordPopover from './RecordPopover.vue'
import TimeBar from './TimeBar.vue'

const BESIDE = 130 // the room words beside a narrow bar take
const BAND = 24 // the height of the band that names the end of a chart's one project
const PARTS = { year: 'month', quarter: 'week', month: 'day', week: 'day', day: 'hour', hour: 'hour' } // what the numbers are counted by
const ROWS = ['many2one', 'many2many', 'selection', 'boolean']

export default {
  name: 'GanttView',

  components: {
    ControlPanel, FieldMenu, GanttArrows, GanttBar, GanttCard, GanttEnds, GanttStrip, RecordCount,
    RecordPopover, TimeBar,
  },

  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },

  setup(props, { expose }) {
    expose({})
    const { action, screens, kind } = givenForLife(props, 'action', 'screens', 'kind')
    const first = firstWeekday()
    // The field the rows are made by; '' for none.
    const rowsOf = ({ search, parts }) => {
      const chosen = search.view.rows
      const searched = search.grouping.value && search.grouping.value.field
      const name = chosen === '-' ? '' : chosen || searched || parts.rows
      return Object.hasOwn(screens.fields, name) && ROWS.includes(screens.fields[name].type) ? name : ''
    }
    const times = useTimes(props, screens.gantt, { first, scales: SCALES, points: false, grouped: (what) => ({ by: PARTS[what.scale.value], rows: rowsOf(what) }), reads: (what) => [rowsOf(what)].filter(Boolean) })
    const rowsBy = computed(() => rowsOf(times))
    const { data, fields, parts, may, model, window, scale, shown, movable } = times
    const inWholes = computed(() => Boolean(parts.whole) && rowsBy.value === parts.whole) // a row for each project
    // A lane's height with its space, the space above and under a row's, the narrowest bar, a bar's height, and the room over a
    // row's bars. The thin bar of the first plan makes a lane higher.
    const sizes = reactive({ lane: parts.firstStart ? 47 : 40, pad: 5, least: 6, bar: 36, head: computed(() => (inWholes.value ? 20 : 0)) })
    useDebugScreen({
      model,
      viewType: kind || 'gantt',
      viewId: screens.ids?.[kind || 'gantt'] || 0,
      actionId: Number(action.id) || 0,
      fields,
    })
    const rowField = computed(() => (rowsBy.value ? fields[rowsBy.value] : null))
    const choices = Object.values(fields).filter((field) => ROWS.includes(field.type) && field.sortable !== false && field.model !== model && ![parts.before, parts.after].includes(field.name))

    // ---- where everything stands ---------------------------------------------------------------

    const track = ref(null)
    const width = ref(0) // nothing is drawn before it is known: bars would jump to their places
    const still = ref(false) // the chart just became wider or narrower: bars stand in their new places at once, without sliding
    const measure = () => {
      if (track.value && track.value.clientWidth !== width.value) {
        still.value = true
        width.value = track.value.clientWidth
        requestAnimationFrame(() => requestAnimationFrame(() => (still.value = false)))
      }
    }
    const watcher = new ResizeObserver(measure)
    watch(track, (element, before) => {
      if (before) {
        watcher.unobserve(before)
      }
      if (element) {
        watcher.observe(element)
        measure()
      }
    })
    const none = { key: '', label: t('None'), value: null }
    // The rows an event stands in: one for each person it is assigned to, or its own without a grouping.
    const groupsOf = (event) => {
      if (!rowField.value) {
        return [{ key: String(event.id), label: event.record.name || `#${event.id}`, value: undefined }]
      }
      const value = event.record[rowsBy.value]
      if (Array.isArray(value)) {
        return value.length ? value.map((id) => ({ key: String(id), label: nameOf(rowField.value.model, id), value: id })) : [none]
      }
      if (value === null || value === undefined || value === '' || (value === false && rowField.value.type !== 'boolean')) {
        return [none]
      }
      return value.id ? [{ key: String(value.id), label: value.name || `#${value.id}`, value: value.id }] : [{ key: String(value), label: formatGroup(value, rowField.value), value }]
    }

    // ---- what is late, the first plan, and moving ------------------------------------------------

    const at = (face) => ((face - window.value.start) / (window.value.stop - window.value.start)) * width.value
    const faceAt = (x) => window.value.start + (((x - track.value.getBoundingClientRect().left) / width.value) * (window.value.stop - window.value.start))
    const planned = usePlan(times)
    const { plan, ghosts, trouble, wholeOf } = planned
    const mayRow = computed(() => Boolean(rowField.value) && may.write && !rowField.value.readonly)
    // What a record is given when it goes from one row to another: in a list of people, one in place of the other.
    const rowValues = (from, to) => {
      if (!mayRow.value || !to || from.key === to.key) {
        return {}
      }
      return { [rowsBy.value]: rowChange(rowField.value, from.value, to.value) }
    }
    const scroller = () => track.value.closest('.gantt-scroll')
    // How each record is drawn, by its id: worked out once for all, so that a bar is drawn anew only when something of it changed.
    const looks = computed(() => new Map(shown.value.map((event) => [event.id, { tint: times.tintOfEvent(event), first: firstTimesOf(event.record, parts), ghost: ghosts.value.get(event.id) || null, trouble: trouble(event), done: isDone(event.record, parts) }])))
    const takes = (event) => {
      const look = looks.value.get(event.id)
      return { times: [look.first, look.ghost].filter(Boolean), beside: besideOf(at(event.stop) - at(event.start), look) ? BESIDE : 0 }
    }

    // The one project all records on screen are part of, whose end then has a band of its own; 0 when there are several.
    const single = computed(() => {
      const ids = parts.whole && !inWholes.value ? new Set(data.events.map((event) => wholeOf(event.record))) : new Set()
      return ids.size === 1 ? [...ids][0] : 0
    })
    const band = computed(() => (single.value && plan.wholes.has(single.value) ? BAND : 0))
    const placeOf = (key) => (rowField.value && rowField.value.selection ? rowField.value.selection.findIndex((choice) => choice.value === key) : -1)
    const rows = computed(() => {
      if (data.over) {
        return []
      }
      const placed = ganttRows(shown.value, window.value, width.value, groupsOf, sizes, takes)
      const sorted = rowField.value ? [...placed].sort((one, other) => (one.key === '') - (other.key === '') || placeOf(one.key) - placeOf(other.key) || one.label.localeCompare(other.label)) : placed
      let top = band.value
      return sorted.map((row) => {
        const here = { ...row, top }
        top += row.height
        return here
      })
    })
    const tall = computed(() => rows.value.reduce((sum, row) => sum + row.height, band.value))
    const rowAt = (y) => {
      const down = y - track.value.getBoundingClientRect().top
      return rows.value.find((row) => down >= row.top && down < row.top + row.height) || null
    }
    const moves = useBarMoves(times, { faceAt, rowAt: (y) => (mayRow.value ? rowAt(y) : null), rowValues, scroller })
    times.holdWhile(moves.busy)
    const links = useLinks(times, { track, warn: moves.warn })

    // ---- when the projects end --------------------------------------------------------------------

    const ends = computed(() => {
      const later = new Map(plan.hidden ? [] : planned.ends.value.map((end) => [end.id, end.to]))
      const drawn = (id, place) => ({ ...plan.wholes.get(id), to: later.get(id) ?? null, ...place })
      if (band.value) {
        return [drawn(single.value, { top: 0, height: tall.value })]
      }
      return inWholes.value ? rows.value.filter((row) => plan.wholes.has(row.value)).map((row) => drawn(row.value, { top: row.top, height: row.height })) : []
    })

    // ---- the time -----------------------------------------------------------------------------------

    const parting = computed(() => divisions(scale.value, window.value, first))
    const named = computed(() => namedEvery(parting.value.cells, width.value))
    const share = (part) => `${((part.stop - part.start) / (window.value.stop - window.value.start)) * 100}%`
    const nowAt = computed(() => (data.now >= window.value.start && data.now < window.value.stop ? at(data.now) : null))
    // On a phone the chart is wider than the screen: each time it shows opens where now is.
    watch([() => width.value > 0, () => window.value.start, () => window.value.stop], () => {
      if (track.value) {
        scroller().scrollLeft = scrolledTo(nowAt.value, scroller().clientWidth - track.value.offsetLeft)
      }
    }, { flush: 'post' })

    // ---- too many to draw: how many each row has in each part of the time -------------------------

    const crowd = computed(() => {
      if (!data.over) {
        return []
      }
      const { rows: name, groups, by } = data.over
      const found = new Map()
      let peak = 1
      for (const group of groups) {
        const [key, value, count] = name ? group : [null, ...group]
        const start = value && faceFrom(value)
        const text = Array.isArray(key) ? String(key[0]) : String(key ?? '')
        if (!found.has(text)) {
          found.set(text, { key: text, label: name ? formatGroup(key, fields[name]) || t('None') : t('Total'), value: Array.isArray(key) ? key[0] : key, cells: [] })
        }
        const length = { month: 30 * DAY, week: 7 * DAY, day: DAY, hour: HOUR }[by]
        if (start !== null && start < window.value.stop && start + length > window.value.start) {
          found.get(text).cells.push({ value, count, left: at(Math.max(start, window.value.start)), width: (at(start + length) - at(start)) - 2 })
          peak = Math.max(peak, count)
        }
      }
      return [...found.values()].map((row) => ({ ...row, cells: row.cells.map((cell) => ({ ...cell, part: cell.count / peak })) }))
    })
    const openCell = (row, cell) => times.openPart(cell.value, row.label, data.over.rows ? [[data.over.rows, '=', row.value ?? false]] : [])

    // ---- making --------------------------------------------------------------------------------------

    // The first bar of each record and how high its middle is, for the arrows.
    const places = computed(() => {
      const found = new Map()
      for (const row of rows.value) {
        for (const bar of row.bars) {
          if (!found.has(bar.event.id)) {
            found.set(bar.event.id, { bar, y: row.top + sizes.head + sizes.pad + (bar.lane * sizes.lane) + (sizes.bar / 2) })
          }
        }
      }
      return found
    })
    const marked = ref(null) // the time marked for a new record: { left, width, top, text }
    const days = parts.type === 'date'
    const fresh = (row) => (rowField.value && row.value !== null && row.value !== undefined ? { [rowsBy.value]: rowField.value.type === 'many2many' ? [row.value] : row.value } : {})
    const mark = (press, row) => {
      if (!may.create) {
        return
      }
      const snap = days ? DAY : snapAt(parts, scale.value)
      const from = Math.floor(faceAt(press.clientX) / snap) * snap
      let to = { start: from, stop: from + snap, whole: days }
      const rest = () => (marked.value = null)
      dragFrom(press, {
        start: () => (data.open = null),
        move: (x) => {
          const face = faceAt(x)
          to = face >= from ? { start: from, stop: Math.max(Math.ceil(face / snap) * snap, from + snap), whole: days } : { start: Math.floor(face / snap) * snap, stop: from + snap, whole: days }
          marked.value = { left: at(to.start), width: at(to.stop) - at(to.start), top: row.top + sizes.head + sizes.pad, text: spanText(to) }
        },
        scrollers: () => [scroller()],
        cancel: rest,
        drop: (x, y) => {
          rest()
          times.startMaking(to, { x, y }, fresh(row))
        },
      })
    }
    // A press on an empty part: a new record of one part's length there.
    const press = (event, row) => {
      if (!may.create || data.making) {
        return
      }
      const part = parting.value.cells.find((cell) => faceAt(event.clientX) < cell.stop)
      if (part) {
        const start = days ? dayOf(part.start) : part.start
        times.startMaking({ start, stop: days ? Math.max(part.stop, start + DAY) : part.stop, whole: days }, { x: event.clientX, y: event.clientY }, fresh(row))
      }
    }
    // Ctrl and the wheel look closer at what is under the pointer; the wheel sideways goes on in time.
    let rested = 0
    const wheel = (event) => {
      const sideways = Math.abs(event.deltaX) > Math.abs(event.deltaY) || event.shiftKey
      if (!event.ctrlKey && !sideways) {
        return
      }
      event.preventDefault()
      if (Date.now() < rested) {
        return
      }
      rested = Date.now() + 350
      if (event.ctrlKey) {
        times.zoom(event.deltaY < 0 ? 1 : -1, faceAt(event.clientX))
      } else {
        times.step((event.deltaX || event.deltaY) > 0 ? 1 : -1)
      }
    }
    const openHead = (part) => {
      const next = { year: 'quarter', quarter: 'month', month: 'week', week: 'day', day: 'day', hour: 'hour' }[scale.value]
      return next !== scale.value && times.scales.includes(next) ? times.goTo(part.start, next) : null
    }
    const openDivision = (part) => {
      const next = { year: 'month', quarter: 'week', month: 'day', week: 'day', day: 'hour', hour: 'hour' }[scale.value]
      return next !== scale.value && times.scales.includes(next) ? times.goTo(part.start, next) : null
    }
    onMounted(() => document.documentElement.classList.add('no-swipe'))
    onBeforeUnmount(() => {
      document.documentElement.classList.remove('no-swipe')
      watcher.disconnect()
    })

    // ---- the keys ----------------------------------------------------------------------------------------

    // Up and down go to the nearest bar above or below the one that has the focus.
    const goToBar = (from, way) => {
      const box = from.getBoundingClientRect()
      const far = (one) => (Math.abs(one.box.top - box.top) * 1000) + Math.abs(one.box.left - box.left)
      const others = [...track.value.querySelectorAll('.gantt-bar')].map((element) => ({ element, box: element.getBoundingClientRect() })).filter((one) => (one.box.top - box.top) * way > 4)
      const [next] = others.sort((one, other) => far(one) - far(other))
      if (next) {
        next.element.focus()
      }
    }
    const pressKey = (event, bar) => {
      const way = { ArrowUp: -1, ArrowDown: 1 }[event.key]
      if (way && !event.ctrlKey && !event.metaKey && !event.altKey) {
        goToBar(event.currentTarget, way)
      } else if (!moves.key(event, bar)) {
        return
      }
      event.preventDefault()
      event.stopPropagation()
    }

    // What a bar says under its name: not what its row says already.
    const second = computed(() => parts.fields.filter((node) => !['name', rowsBy.value].includes(node.attrs.name)).slice(0, 3))
    const isEmpty = computed(() => data.ready && !data.over && !data.events.length)
    const startNew = () => times.search.open('new')
    const keepRows = (name) => times.keep('rows', name || '-')
    // The row a bar is about to go to, when that is another than its own.
    const isTarget = (row) => Boolean(moves.drag.row) && moves.drag.row.key === row.key && moves.drag.from.key !== row.key
    const listBehind = () => times.search.openWithin(planned.behindDomain(), t('Behind'))
    provide('gantt', { times, fields, parts, window, width, sizes, at, second, movable, openCard: times.openCard, moving: moves.moving, drag: moves.drag, pick: moves.pick, step: moves.step, settle: moves.settle, linked: moves.linked, mayLink: links.mayLink, link: links.link, drawLink: links.drawLink, pressKey })
    return {
      t,
      times, data, may, fields, track, rows, tall, band, parting, named, share, width, still, nowAt, crowd, openCell, marked, mark, press, wheel, openHead, openDivision, isEmpty, startNew, keepRows, listBehind, isTarget,
      choices, rowField, rowsBy, movable, sizes, formatNumber, scale, looks, places, ends, plan, ghosts, planEnds: planned.ends, accept: planned.accept, toggleChain: planned.toggleChain,
      drag: moves.drag, along: moves.along, linked: moves.linked, setAlong: moves.setAlong, line: links.line,
    }
  },
}
</script>

<template>
  <div class="board-page time-page">
    <ControlPanel :crumbs="crumbs">
      <template #left><button v-if="may.create" class="btn primary" type="button" @click="startNew">{{ t('New') }}</button></template>
      <template #right><span class="pager"><span class="pager-text"><RecordCount :count="data.count" :action="action" /></span></span></template>
    </ControlPanel>
    <TimeBar :times="times">
      <button v-if="plan.hidden && plan.behind.length" class="btn gantt-hidden quiet" type="button" @click="plan.hidden = false"><span class="gantt-sign" aria-hidden="true" />{{ t('{0} behind', formatNumber(plan.behind.length)) }}</button>
      <button v-if="linked && movable" class="btn gantt-switch" type="button" role="switch" :aria-checked="along" :title="t('On: what waits for a bar moves with it, each keeping its gap. Off: only the bar you drag moves.')" @click="setAlong(!along)"><i aria-hidden="true" />{{ t('Move what waits along') }}</button>
      <FieldMenu :options="choices" :chosen="rowsBy ? [rowsBy] : []" :none="t('None')" @pick="keepRows"><span class="muted">{{ t('Rows') }}</span> {{ rowField ? rowField.label : t('None') }} ▾</FieldMenu>
    </TimeBar>
    <transition name="gantt-strip"><GanttStrip v-if="data.ready && (plan.behind.length || plan.many || plan.failed) && !plan.hidden" :plan="plan" :ends="planEnds" :may-move="movable" :accept="accept" @list="listBehind" @hide="plan.hidden = true" /></transition>
    <div v-if="!data.ready" class="empty">{{ t('Cooking...') }}</div>
    <div v-else class="gantt-scroll time-sheet" @wheel="wheel">
      <div class="gantt" :class="`by-${scale}`">
        <div class="gantt-corner">{{ rowField ? rowField.label : '' }}</div>
        <div class="gantt-heads">
          <div class="gantt-line"><button v-for="part in parting.heads" :key="part.start" type="button" :style="{width: share(part)}" @click="openHead(part)">{{ part.label }}</button></div>
          <div class="cells gantt-line" :class="{sparse: named > 1}"><button v-for="(part, place) in parting.cells" :key="part.start" type="button" :class="{off: part.off, today: data.now >= part.start && data.now < part.stop}" :style="{width: share(part)}" :aria-label="part.label" @click="openDivision(part)">{{ place % named ? '' : part.label }}</button></div>
        </div>
        <div class="gantt-names">
          <div v-if="band" class="band gantt-name" :style="{height: `${band}px`}" />
          <div v-for="row in rows" :key="row.key" class="gantt-name" :class="{target: isTarget(row)}" :style="{height: `${row.height}px`}" :title="row.label"><span>{{ row.label }}</span><span v-if="rowField" class="muted num">{{ formatNumber(row.bars.length) }}</span></div>
          <div v-for="row in crowd" :key="row.key" class="gantt-name" :style="{height: `${sizes.lane}px`}" :title="row.label"><span>{{ row.label }}</span></div>
        </div>
        <div ref="track" class="gantt-track" :class="{still}" :style="{minHeight: `${tall}px`}">
          <div class="gantt-grid" aria-hidden="true"><i v-for="part in parting.cells" :key="part.start" :class="{off: part.off}" :style="{width: share(part)}" /></div>
          <div v-if="band" class="gantt-band" :style="{height: `${band}px`}" />
          <div v-for="row in rows" :key="row.key" class="gantt-row" :class="{target: isTarget(row)}" :style="{height: `${row.height}px`}" @pointerdown="mark($event, row)" @click="press($event, row)">
            <GanttBar v-for="bar in width ? row.bars : []" :key="bar.key" :bar="bar" :row="row" :look="looks.get(bar.event.id)" :chained="plan.chain.has(bar.event.id)" :faded="plan.chain.size > 0 && !plan.chain.has(bar.event.id)" />
          </div>
          <div v-for="row in crowd" :key="row.key" class="gantt-row" :style="{height: `${sizes.lane}px`}">
            <button v-for="cell in row.cells" :key="cell.value" class="cal-count cell" type="button" :style="{left: `${cell.left}px`, width: `${cell.width}px`, '--part': cell.part}" @click="openCell(row, cell)">{{ cell.width > 26 ? formatNumber(cell.count) : '' }}</button>
          </div>
          <GanttArrows v-if="width" :places="places" :ghosts="ghosts" :chain="plan.chain" :line="line" :tall="tall" />
          <GanttEnds v-if="width && ends.length" :ends="ends" :chained="plan.chained" @chain="toggleChain" />
          <div v-if="nowAt !== null" class="gantt-now" :style="{left: `${nowAt}px`}" />
          <div v-if="marked" class="gantt-marked" :style="{left: `${marked.left}px`, width: `${marked.width}px`, top: `${marked.top}px`, height: `${sizes.bar}px`}"><span class="gantt-says">{{ marked.text }}</span></div>
        </div>
      </div>
      <div v-if="isEmpty" class="empty">{{ t('Nothing in this time.') }}</div>
    </div>
    <p class="sr" aria-live="polite">{{ drag.text }}</p>
    <RecordPopover v-slot="{event}" :times="times"><GanttCard :event="event" :trouble="looks.has(event.id) ? looks.get(event.id).trouble : null" :ghost="ghosts.get(event.id) || null" /></RecordPopover>
  </div>
</template>
