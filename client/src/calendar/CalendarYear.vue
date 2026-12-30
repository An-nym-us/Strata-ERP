<script>
// A year as twelve small months, each day as dark as it is full. A day opens by itself, and so does a month.
import { computed } from 'vue'

import { formatNumber } from '../server/moments.js'
import { DAY, dayOf, monthName, perDay, stepped, weekdayName, weeksOf, windowOf } from './timeline.js'
import { givenForLife } from '../shared/for-life.js'

export default {
  name: 'CalendarYear',
  props: { times: Object },

  setup(props, { expose }) {
    expose({})
    const { data, window, first, shown, goTo } = givenForLife(props, 'times').times
    const counts = computed(() => perDay(shown.value, window.value, data.over && data.over.groups))
    const peak = computed(() => Math.max(1, ...counts.value.values()))
    const months = computed(() => Array.from({ length: 12 }, (_month, at) => {
      const month = windowOf('month', stepped('month', window.value.start, at), first)
      const days = weeksOf(month, first).flatMap((start) => Array.from({ length: 7 }, (_day, day) => start + (day * DAY)))
      return { start: month.start, name: monthName(month.start), days: days.map((day) => (day >= month.start && day < month.stop ? day : 0)) }
    }))
    const names = computed(() => weeksOf(window.value, first).slice(0, 1).flatMap((start) => Array.from({ length: 7 }, (_, day) => weekdayName(start + (day * DAY), 'narrow'))))
    const number = (day) => new Date(day).getUTCDate()
    const said = (day) => formatNumber(counts.value.get(day) || 0)
    return { months, names, counts, peak, number, said, goTo, isToday: (day) => day === dayOf(data.now) }
  },
}
</script>

<template>
  <div class="cal-year">
    <section v-for="(month, at) in months" :key="month.start" class="cal-small" :style="{'--i': `${at * 20}ms`}">
      <button class="cal-small-name" type="button" @click="goTo(month.start, 'month')">{{ month.name }}</button>
      <div class="cal-small-days">
        <span v-for="(name, index) in names" :key="index" class="muted">{{ name }}</span>
        <template v-for="(day, index) in month.days" :key="index">
          <button v-if="day" type="button" :class="{full: counts.get(day), today: isToday(day)}" :style="{'--part': (counts.get(day) || 0) / peak}" :title="said(day)" @click="goTo(day, 'day')">{{ number(day) }}</button>
          <span v-else />
        </template>
      </div>
    </section>
  </div>
</template>
