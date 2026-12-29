<script>
// Some days side by side with what lies on them as bars across: a week of the month's calendar, and
// the line of whole days above a week's hours. `row` is what timeline.js' rowOf gives.
import { timeText } from './timeline.js'
import { givenForLife } from '../shared/for-life.js'

export default {
  name: 'DayRow',
  props: { row: Object, days: Number, times: Object, lane: Number, top: { type: Number, default: 0 }, lifted: Number },
  emits: ['pick', 'stretch'],

  setup(props, { expose }) {
    expose({})
    const { movable, tintOfEvent, openCard, parts, data } = givenForLife(props, 'times').times
    const place = (bar) => {
      const part = 100 / props.days
      return { left: `calc(${bar.from * part}% + 3px)`, width: `calc(${bar.span * part}% - 6px)`, top: `${props.top + (bar.lane * props.lane)}px`, height: `${props.lane - 3}px` }
    }
    // A bar for what fills days; what has its hours within one day is a dot, its time and its name.
    const light = (event) => !event.whole && Math.floor(event.start / 86400000) === Math.floor((event.stop - 1) / 86400000)
    return { movable, tintOfEvent, openCard, parts, data, place, light, timeText }
  },
}
</script>

<template>
  <button
    v-for="bar in row.bars" :key="bar.event.id" class="time-event" :class="[`tint-${tintOfEvent(bar.event)}`, {light: light(bar.event), begins: bar.begins, ends: bar.ends, lifted: lifted === bar.event.id, grab: movable, on: data.open && data.open.event.id === bar.event.id}]" :style="place(bar)" type="button" :title="bar.event.record.name"
    @pointerdown.stop="movable && $emit('pick', {press: $event, event: bar.event})" @click.stop="openCard(bar.event, $event)"
  >
    <span v-if="light(bar.event) && !parts.hideTime" class="when">{{ timeText(bar.event.start) }}</span><span class="what">{{ bar.event.record.name || `#${bar.event.id}` }}</span>
    <i v-if="movable && bar.ends && !light(bar.event)" class="stretch" @pointerdown.stop="$emit('stretch', {press: $event, event: bar.event})" />
  </button>
</template>
