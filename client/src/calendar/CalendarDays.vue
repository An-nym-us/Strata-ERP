<script>
// One day or a week with its hours. What overlaps stands side by side; whole days and what is longer
// than one lie in the line above. The hours are drawn taller with + or the wheel and Ctrl, down to
// single minutes. A block is dragged to another time, or longer and shorter by its edges.
import { computed, nextTick, onMounted, ref, watch } from 'vue'

import { dragFrom } from '../shared/drag.js'
import { formatNumber } from '../server/moments.js'
import { DAY, HOUR, MINUTE, dayOf, dayOfTimes, perDay, rowOf, snapped, spanText, timeText, weekdayName } from './timeline.js'
import { t } from '../shared/texts.js'
import { givenForLife } from '../shared/for-life.js'
import DayRow from './DayRow.vue'
import FieldValue from '../fields/FieldValue.vue'

// How tall an hour is, how far apart its lines are and what a drag moves by, in minutes.
export const ZOOMS = [
  { tall: 48, line: 60, snap: 15 },
  { tall: 96, line: 30, snap: 15 },
  { tall: 192, line: 15, snap: 5 },
  { tall: 384, line: 5, snap: 1 },
  { tall: 1200, line: 1, snap: 1 },
]
const LANE = 23
const OPENS = 7 // the hour at the top when a day is opened

export default {
  name: 'CalendarDays',
  components: { DayRow, FieldValue },
  props: { times: Object, days: Number, zoom: Number },
  emits: ['zoom'],

  setup(props, { emit, expose }) {
    expose({})
    const { data, window, shown, parts, movable, may, move, startMaking, goTo, tintOfEvent, openCard, openPart } = givenForLife(props, 'times').times
    const scroller = ref(null)
    const drag = ref(null) // the record being moved, or a new one being marked, with its times as they would be
    const level = computed(() => ZOOMS[props.zoom])
    const long = (event) => event.whole || event.stop - event.start >= DAY
    const top = computed(() => rowOf(shown.value.filter(long), window.value.start, props.days, 4))
    const lanes = computed(() => Math.max(0, ...top.value.bars.map((bar) => bar.lane + 1)) + (top.value.hidden.some(Boolean) ? 1 : 0))
    const tops = computed(() => (Math.max(1, lanes.value) * LANE) + 6)
    const counts = computed(() => data.over && perDay([], window.value, data.over.groups)) // too many to draw: how many each day has
    const least = computed(() => (22 / level.value.tall) * HOUR) // a block is never too low to read
    const timed = computed(() => {
      const still = shown.value.filter((event) => !long(event) && !(drag.value && drag.value.id === event.id))
      return drag.value ? [...still, drag.value] : still
    })
    const columns = computed(() => Array.from({ length: props.days }, (_, at) => {
      const day = window.value.start + (at * DAY)
      return { day, name: `${weekdayName(day)} ${new Date(day).getUTCDate()}`, blocks: dayOfTimes(timed.value, day, least.value) }
    }))
    const lines = computed(() => Array.from({ length: (24 * 60) / level.value.line }, (_, at) => at * level.value.line))
    const whole = computed(() => parts.type === 'date')

    // ---- where the pointer is ----
    const faceAt = (x, y) => {
      const cells = [...scroller.value.querySelectorAll('.cal-column')]
      const at = Math.max(0, cells.findLastIndex((cell) => cell.getBoundingClientRect().left <= x))
      const box = cells[at].getBoundingClientRect()
      return columns.value[at].day + (Math.min(Math.max((y - box.top) / box.height, 0), 1) * DAY)
    }
    const snap = () => level.value.snap * MINUTE
    function slide(press, event, shape) {
      const from = faceAt(press.clientX, press.clientY)
      const show = (times) => (drag.value = { ...event, ...times })
      dragFrom(press, {
        start: () => {
          data.open = null
          show({})
        },
        move: (x, y) => show(shape(snapped(faceAt(x, y) - from, snap()))),
        scrollers: () => [scroller.value],
        cancel: () => (drag.value = null),
        drop: async () => {
          const { start, stop } = drag.value
          if (start !== event.start || stop !== event.stop) {
            Object.assign(event, { start, stop }) // it stays where it was put while it is saved
            drag.value = null // before it is saved: by the end another one may be on its way
            await move(event, { start, stop, whole: false })
          } else {
            drag.value = null
          }
        },
      })
    }
    const pick = (press, event) => movable && slide(press, event, (by) => ({ start: event.start + by, stop: event.stop + by }))
    const stretch = (press, event, end) => slide(press, event, (by) => (end ? { stop: Math.max(event.stop + by, event.start + snap()) } : { start: Math.min(event.start + by, event.stop - snap()) }))
    // A drag over empty hours marks a new record's time.
    const mark = (press) => {
      if (!may.create || whole.value || data.over) {
        return
      }
      const from = Math.floor(faceAt(press.clientX, press.clientY) / snap()) * snap()
      const times = { start: from, stop: from + Math.max(snap(), 15 * MINUTE), whole: false }
      dragFrom(press, {
        start: () => (drag.value = { id: 0, record: { name: '' }, ...times }),
        move: (x, y) => {
          const to = snapped(faceAt(x, y), snap())
          Object.assign(times, to >= from ? { start: from, stop: Math.max(to, from + snap()) } : { start: to, stop: from })
          drag.value = { id: 0, record: { name: '' }, ...times }
        },
        scrollers: () => [scroller.value],
        cancel: () => (drag.value = null),
        drop: (x, y) => {
          drag.value = null
          startMaking(times, { x, y })
        },
      })
    }
    const press = (event) => {
      if (may.create && !whole.value && !data.over && !data.making) {
        const hour = Math.min(HOUR, level.value.line * MINUTE)
        const start = Math.floor(faceAt(event.clientX, event.clientY) / hour) * hour
        startMaking({ start, stop: start + HOUR, whole: false }, { x: event.clientX, y: event.clientY })
      }
    }
    const pressTop = (event, day) => {
      if (may.create && (whole.value || parts.allDay) && !data.over && !data.making) {
        startMaking({ start: day, stop: day + DAY, whole: true }, { x: event.clientX, y: event.clientY })
      }
    }
    // The bars above move by days.
    const pickTop = (down, event, grow) => {
      const from = dayOf(faceAt(down.clientX, down.clientY))
      let to = event
      dragFrom(down, {
        take: grow ? null : down.target.closest('.time-event'),
        start: () => (data.open = null),
        move: (x, y) => {
          const by = dayOf(faceAt(x, y)) - from
          to = grow ? { start: event.start, stop: Math.max(event.stop + by, event.start + DAY), whole: event.whole } : { start: event.start + by, stop: event.stop + by, whole: event.whole }
        },
        drop: async () => {
          if (to.start !== event.start || to.stop !== event.stop) {
            await move(event, to)
          }
        },
      })
    }

    // ---- closer and wider: what is under the pointer stays there ----
    async function zoomTo(to, y = scroller.value.clientHeight / 2) {
      if (!ZOOMS[to]) {
        return
      }
      const element = scroller.value
      const at = (element.scrollTop + y) / element.scrollHeight
      emit('zoom', to)
      await nextTick()
      element.scrollTop = (at * element.scrollHeight) - y
    }
    const wheel = (event) => {
      if (event.ctrlKey) {
        event.preventDefault()
        zoomTo(props.zoom + (event.deltaY < 0 ? 1 : -1), event.clientY - scroller.value.getBoundingClientRect().top)
      }
    }
    // Opens at the morning, or at the hour that was pressed, or earlier where something is.
    const settle = async () => {
      await nextTick()
      const starts = timed.value.filter((event) => event.start >= window.value.start).map((event) => (event.start - dayOf(event.start)) / HOUR)
      const said = new Date(props.times.place.value).getUTCHours()
      const hour = props.times.search.view.at.includes('T') ? said : Math.max(0, Math.min(OPENS, ...starts))
      if (scroller.value) {
        scroller.value.scrollTop = hour * level.value.tall
      }
    }
    onMounted(settle)
    watch(() => data.ready, settle)

    const place = (block) => ({ top: `${block.top * 100}%`, height: `calc(${block.height * 100}% - 2px)`, left: `calc(${(block.column / block.columns) * 100}% + 1px)`, width: `calc(${100 / block.columns}% - 3px)` })
    const nowAt = computed(() => ((data.now - dayOf(data.now)) / DAY) * 100)
    const isToday = (day) => day === dayOf(data.now)
    const roomy = (block) => block.height * 24 * level.value.tall
    return { scroller, data, counts, openPart, formatNumber, level, top, tops, columns, lines, drag, whole, movable, parts, pick, stretch, mark, press, pressTop, pickTop, wheel, zoomTo, place, nowAt, isToday, roomy, tintOfEvent, openCard, goTo, timeText, spanText, MINUTE, LANE, t }
  },
}
</script>

<template>
  <div class="cal-days" :style="{'--days': days}">
    <div class="cal-heads">
      <span class="cal-axis" />
      <button v-for="column in columns" :key="column.day" class="cal-head" :class="{today: isToday(column.day)}" type="button" @click="goTo(column.day, 'day')">{{ column.name }}</button>
    </div>
    <div class="cal-tops" :style="{height: `${tops}px`}">
      <span class="cal-axis muted">{{ t('All day') }}</span>
      <div class="cal-strip">
        <div v-for="(column, at) in columns" :key="column.day" class="cal-top" @click="pressTop($event, column.day)"><button v-if="counts && counts.get(column.day)" class="cal-count low" type="button" @click.stop="openPart(new Date(column.day).toISOString().slice(0, 10), column.name)">{{ formatNumber(counts.get(column.day)) }}</button><button v-if="top.hidden[at]" class="cal-more" type="button" @click.stop="goTo(column.day, 'day')">{{ t('{0} more', top.hidden[at]) }}</button></div>
        <DayRow :row="top" :days="days" :times="times" :lane="LANE" :top="3" @pick="({press, event}) => pickTop(press, event, false)" @stretch="({press, event}) => pickTop(press, event, true)" />
      </div>
    </div>
    <div v-show="!whole" ref="scroller" class="cal-scroll" @wheel="wheel">
      <div class="cal-hours" :style="{height: `${level.tall * 24}px`}">
        <div class="cal-axis"><span v-for="line in lines" :key="line" :class="{minor: line % 60}" :style="{top: `${line / 1440 * 100}%`}">{{ timeText(line * MINUTE) }}</span></div>
        <div v-for="column in columns" :key="column.day" class="cal-column" :class="{today: isToday(column.day)}" :style="{'--line-step': `${level.line / 60 * level.tall}px`}" @pointerdown="mark" @click="press">
          <div v-if="isToday(column.day)" class="cal-now" :style="{top: `${nowAt}%`}" />
          <button
            v-for="block in column.blocks" :key="block.event.id" class="block time-event" :class="[`tint-${tintOfEvent(block.event)}`, {begins: block.begins, ends: block.ends, moving: drag && drag.id === block.event.id, grab: movable, on: data.open && data.open.event.id === block.event.id}]" :style="place(block)" type="button" :title="block.event.record.name"
            @pointerdown.stop="pick($event, block.event)" @click.stop="openCard(block.event, $event)"
          >
            <span class="what">{{ block.event.record.name }}</span>
            <span v-if="roomy(block) > 36 || drag && drag.id === block.event.id" class="when">{{ timeText(block.event.start) }} – {{ timeText(block.event.stop) }}</span>
            <span v-if="roomy(block) > 70 && block.event.id" class="more"><template v-for="node in parts.fields.slice(0, 3)" :key="node.attrs.name"><FieldValue v-if="node.attrs.name !== 'name'" :field="times.fields[node.attrs.name]" :attrs="node.attrs" :value="block.event.record[node.attrs.name]" :record="block.event.record" /></template></span>
            <i v-if="movable && block.begins" class="stretch up" @pointerdown.stop="stretch($event, block.event, false)" />
            <i v-if="movable && block.ends" class="down stretch" @pointerdown.stop="stretch($event, block.event, true)" />
          </button>
        </div>
      </div>
    </div>
  </div>
</template>
