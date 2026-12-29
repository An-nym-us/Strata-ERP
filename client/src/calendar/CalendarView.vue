<script>
// A model's records on a calendar, drawn from its calendar view: a year, a month, a week or a day.
// With more records than can be drawn the days show how many they have. On a phone it opens as an
// agenda list of the same records, and the Calendar switch shows the grid instead.
import { computed, ref, watch } from 'vue'

import { device } from '../shared/device.js'
import { t } from '../shared/texts.js'
import { useDebugScreen } from '../debug/debug-screen.js'
import { agendaAt, daysOver } from './agenda.js'
import { DAY, dayOf, firstWeekday, nowFace, weekStart } from './timeline.js'
import { useTimes } from './times.js'
import CalendarDays, { ZOOMS } from './CalendarDays.vue'
import { givenForLife } from '../shared/for-life.js'
import CalendarMonth from './CalendarMonth.vue'
import CalendarYear from './CalendarYear.vue'
import ControlPanel from '../search/ControlPanel.vue'
import RecordCount from '../search/RecordCount.vue'
import RecordPopover from './RecordPopover.vue'
import TimeBar from './TimeBar.vue'

export default {
  name: 'CalendarView',
  components: { CalendarDays, CalendarMonth, CalendarYear, ControlPanel, RecordCount, RecordPopover, TimeBar },
  props: { action: Object, screens: Object, trail: Object, kind: String, crumbs: Array },

  setup(props, { expose }) {
    expose({})
    const { action, screens, kind } = givenForLife(props, 'action', 'screens', 'kind')
    const first = firstWeekday()
    const zoom = ref(0) // how tall the hours are
    const times = useTimes(props, screens.calendar, {
      first,
      scales: ['year', 'month', 'week', 'day'],
      points: true,
      grouped: () => ({ by: 'day', rows: '' }),
      // A month shows the days before and after it that fill its weeks.
      widen: ({ start, stop }, { scale }) => (scale.value === 'month' ? { start: weekStart(start, first), stop: weekStart(stop - DAY, first) + (7 * DAY) } : { start, stop }),
    })
    useDebugScreen({
      model: action.res_model,
      viewType: kind || 'calendar',
      viewId: screens.ids?.[kind || 'calendar'] || 0,
      actionId: Number(action.id) || 0,
      fields: screens.fields,
    })
    const hours = computed(() => ['week', 'day'].includes(times.scale.value))
    // The agenda is the phone's default; the Calendar switch shows the grid, and the scale switches keep working.
    const phoneAgenda = ref(true)
    const agenda = computed(() => device.phone && phoneAgenda.value)
    const today = dayOf(nowFace())
    const days = computed(() => (agenda.value ? agendaAt(times.shown.value, today, times.window.value) : []))
    // An agenda opens at today and not at the first day of its month; "Today" and another month put the days before away again.
    const earlier = ref(false)
    const over = computed(() => (earlier.value ? 0 : daysOver(days.value, today, times.window.value.start)))
    watch(() => times.window.value.start, () => (earlier.value = false))
    const goingToday = {
      ...times,
      today() {
        earlier.value = false
        return times.today()
      },
    }
    const startNew = () => times.search.open('new')
    return { earlier, over, goingToday, times, days, today, zoom, hours, data: times.data, scale: times.scale, window: times.window, may: times.may, startNew, ZOOMS, t, device, agenda, phoneAgenda }
  },
}
</script>

<template>
  <div class="board-page time-page">
    <ControlPanel :crumbs="crumbs">
      <template #left><button v-if="may.create" class="btn primary" type="button" @click="startNew">{{ t('New') }}</button></template>
      <template #right><span class="pager"><span class="pager-text"><RecordCount :count="data.count" :action="action" /></span></span></template>
    </ControlPanel>
    <TimeBar :times="goingToday">
      <span v-if="device.phone" class="kinds" role="group">
        <button class="kind word" type="button" :class="{on: agenda}" :aria-pressed="agenda" @click="phoneAgenda = true">{{ t('Agenda') }}</button>
        <button class="kind word" type="button" :class="{on: !agenda}" :aria-pressed="!agenda" @click="phoneAgenda = false">{{ t('Calendar') }}</button>
      </span>
      <span v-if="hours && times.parts.type !== 'date'" class="kinds" role="group">
        <button class="kind" type="button" :title="t('Lower hours')" :aria-label="t('Lower hours')" :disabled="!zoom" @click="zoom -= 1">↧</button>
        <button class="kind" type="button" :title="t('Taller hours')" :aria-label="t('Taller hours')" :disabled="zoom === ZOOMS.length - 1" @click="zoom += 1">↥</button>
      </span>
    </TimeBar>
    <div v-if="!data.ready" class="empty">{{ t('Cooking...') }}</div>
    <div v-else class="time-sheet">
      <ul v-if="agenda" class="agenda">
        <li v-if="over"><button class="agenda-earlier btn" type="button" @click="earlier = true">{{ t('Earlier days ({0})', over) }}</button></li>
        <template v-for="one in days.slice(over)" :key="one.day">
          <li class="agenda-day" :class="{today: one.day === today}">{{ one.label }}</li>
          <li v-for="{event, when} in one.events" :key="event.id">
            <button class="agenda-row" type="button" @click="times.search.open(event.id)">
              <i class="tint-mark" :class="`tint-${times.tintOfEvent(event)}`" />
              <span class="agenda-name">{{ event.record.name || `#${event.id}` }}</span>
              <span class="agenda-when muted">{{ when }}</span>
            </button>
          </li>
        </template>
        <li v-if="!days.length && !data.over" class="empty">{{ t('No records match.') }}</li>
      </ul>
      <transition v-else name="time" mode="out-in">
        <CalendarYear v-if="scale === 'year'" :key="`y${window.start}`" :times="times" />
        <CalendarMonth v-else-if="scale === 'month'" :key="`m${window.start}`" :times="times" />
        <CalendarDays v-else :key="scale + window.start" :times="times" :days="scale === 'day' ? 1 : 7" :zoom="zoom" @zoom="zoom = $event" />
      </transition>
    </div>
    <RecordPopover :times="times" />
  </div>
</template>
