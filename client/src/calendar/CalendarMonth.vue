<script>
// A month of days. Bars lie across the days they take; a day with more than there is room for says
// how many more and opens by itself. A bar is dragged to another day or longer by its end, and a
// press or a drag over empty days makes a new record there.
import { computed, onBeforeUnmount, onMounted, ref } from 'vue'

import { dragFrom } from '../shared/drag.js'
import { formatNumber } from '../server/moments.js'
import { DAY, HOUR, dayOf, perDay, rowOf, weekdayName, weeksOf } from './timeline.js'
import { t } from '../shared/texts.js'
import { givenForLife } from '../shared/for-life.js'
import DayRow from './DayRow.vue'

const LANE = 21 // the height of one bar with its space, and of the line with the day's number
const HEAD = 28

export default {
  name: 'CalendarMonth',
  components: { DayRow },
  props: { times: Object },

  setup(props, { expose }) {
    expose({})
    const { data, window, first, shown, parts, movable, may, move, startMaking, goTo, openPart, fields } = givenForLife(props, 'times').times
    const root = ref(null)
    const tall = ref(120)
    const drag = ref(null) // { id, start, stop }: what is being moved or marked, as it would lie
    const weeks = computed(() => weeksOf(window.value, first))
    const most = computed(() => Math.max(1, Math.floor((tall.value - HEAD) / LANE)))
    const counts = computed(() => (data.over ? perDay([], window.value, data.over.groups) : null))
    const peak = computed(() => Math.max(1, ...(counts.value ? counts.value.values() : [])))
    const rows = computed(() => weeks.value.map((start) => ({ start, days: Array.from({ length: 7 }, (_, at) => start + (at * DAY)), row: rowOf(shown.value, start, 7, most.value) })))
    const names = computed(() => rows.value[0].days.map((day) => weekdayName(day)))
    const inDrag = (day) => Boolean(drag.value) && day < drag.value.stop && day + DAY > drag.value.start && !(drag.value.stop > drag.value.start && drag.value.stop === day)

    const watcher = new ResizeObserver(() => {
      const week = root.value && root.value.querySelector('.cal-week')
      if (week) {
        tall.value = week.clientHeight
      }
    })
    onMounted(() => watcher.observe(root.value))
    onBeforeUnmount(() => watcher.disconnect())

    const dayAt = (x, y) => {
      const cell = document.elementsFromPoint(x, y).map((element) => element.closest('.cal-day')).find(Boolean)
      return cell ? Number(cell.dataset.day) : null
    }
    // `shape(event, days)`: the record's times when the pointer went that many days.
    const slide = (press, event, take, shape) => {
      const from = dayAt(press.clientX, press.clientY)
      let to = event
      dragFrom(press, {
        take,
        start: () => {
          data.open = null
          drag.value = { id: event.id, start: event.start, stop: event.stop }
        },
        move: (x, y) => {
          const day = dayAt(x, y)
          if (day !== null) {
            to = shape(event, day - from)
            drag.value = { id: event.id, start: to.start, stop: to.stop }
          }
        },
        cancel: () => (drag.value = null),
        drop: async () => {
          drag.value = null
          if (to.start !== event.start || to.stop !== event.stop) {
            await move(event, to)
          }
        },
      })
    }
    const shifted = (event, by) => ({ start: event.start + by, stop: event.stop + by, whole: event.whole })
    const pick = (press, event) => slide(press, event, press.currentTarget || press.target.closest('.time-event'), shifted)
    const stretch = (press, event) => slide(press, event, null, (one, by) => ({ start: one.start, stop: Math.max(one.stop + by, one.start + (one.whole ? DAY : HOUR)), whole: one.whole }))

    // Days chosen for a new record: whole where the record can be of whole days, else the working day.
    const newOver = (from, to, press) => {
      const [start, last] = [Math.min(from, to), Math.max(from, to)]
      const whole = parts.type === 'date' || Boolean(parts.allDay)
      startMaking(whole ? { start, stop: last + DAY, whole } : { start: start + (9 * HOUR), stop: last + (17 * HOUR), whole }, { x: press.clientX, y: press.clientY })
    }
    const mark = (press, day) => {
      if (!may.create || data.over) {
        return
      }
      let to = day
      dragFrom(press, {
        start: () => (drag.value = { id: 0, start: day, stop: day + DAY }),
        move: (x, y) => {
          to = dayAt(x, y) ?? to
          drag.value = { id: 0, start: Math.min(day, to), stop: Math.max(day, to) + DAY }
        },
        cancel: () => (drag.value = null),
        drop: (x, y) => {
          drag.value = null
          newOver(day, to, { clientX: x, clientY: y })
        },
      })
    }
    const press = (event, day) => may.create && !data.over && !data.making && newOver(day, day, event)
    const openCount = (day) => openPart(new Date(day).toISOString().slice(0, 10), fields[parts.start].label)
    const number = (day) => new Date(day).getUTCDate()
    const outside = (day) => day < window.value.start || day >= window.value.stop
    return { root, data, rows, names, counts, peak, drag, inDrag, pick, stretch, mark, press, goTo, openCount, number, outside, isToday: (day) => day === dayOf(data.now), formatNumber, movable, LANE, HEAD, t }
  },
}
</script>

<template>
  <div ref="root" class="cal-month">
    <div class="cal-names"><span v-for="name in names" :key="name">{{ name }}</span></div>
    <div v-for="week in rows" :key="week.start" class="cal-week">
      <div v-for="(day, at) in week.days" :key="day" class="cal-day" :class="{outside: outside(day), today: isToday(day), target: inDrag(day), off: [0, 6].includes(new Date(day).getUTCDay())}" :data-day="day" @pointerdown="mark($event, day)" @click="press($event, day)">
        <button class="cal-number" type="button" :title="t('Day')" @pointerdown.stop @click.stop="goTo(day, 'day')">{{ number(day) }}</button>
        <button v-if="counts && counts.get(day)" class="cal-count" type="button" :style="{'--part': counts.get(day) / peak}" @click.stop="openCount(day)">{{ formatNumber(counts.get(day)) }}</button>
        <button v-if="week.row.hidden[at]" class="cal-more" type="button" @pointerdown.stop @click.stop="goTo(day, 'day')">{{ t('{0} more', week.row.hidden[at]) }}</button>
      </div>
      <DayRow :row="week.row" :days="7" :times="times" :lane="LANE" :top="HEAD" :lifted="drag ? drag.id : 0" @pick="({press, event}) => pick(press, event)" @stretch="({press, event}) => stretch(press, event)" />
    </div>
  </div>
</template>
