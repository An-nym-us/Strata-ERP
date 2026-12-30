<script>
// When each project (or whatever a chart's records are part of) ends, as a line across its rows with its name; fainter, when
// it was to end by the first plan; dashed, when it would end with what is late now. A press on the name marks the chain of
// records that decides it.
import { computed, inject } from 'vue'

import { endTexts } from './plan.js'
import { t } from '../shared/texts.js'

const ROOM = 170 // so far from another line a line has room for its words

export default {
  name: 'GanttEnds',
  // ends: [{ id, name, stop, first, to, top, height }], `to` null where nothing late moves it; chained: the id whose chain is marked
  props: { ends: Array, chained: Number },
  emits: ['chain'],

  setup(props, { expose }) {
    expose({})
    const { window, at, linked } = inject('gantt')
    const inside = (face) => face !== null && face > window.value.start && face <= window.value.stop
    const drawn = computed(() =>
      props.ends.map((end) => {
        const later = end.to !== null && end.to > end.stop ? end.to : null
        const first = end.first !== null && end.first !== end.stop && inside(end.first) ? end.first : null
        const [now, then, was] = endTexts(end.stop, later ?? end.stop, first ?? end.stop)
        return {
          ...end,
          beyond: end.stop > window.value.stop,
          here: inside(end.stop),
          x: at(Math.min(end.stop, window.value.stop)),
          text: t('{0} ends {1}', end.name, now),
          first: first && { x: at(first), text: t('first planned {0}', was), told: Math.abs(at(first) - at(end.stop)) > ROOM },
          later: later && inside(later) && { x: at(later), text: t('would end {0}', then) },
        }
      }),
    )
    return { drawn, linked, t }
  },
}
</script>

<template>
  <div v-for="end in drawn" :key="end.id" class="gantt-ends" :style="{top: `${end.top}px`, height: `${end.height}px`}">
    <i v-if="end.first" class="first gantt-end" :style="{left: `${end.first.x}px`}" :title="`${end.name}: ${end.first.text}`"><span v-if="end.first.told">{{ end.first.text }}</span></i>
    <i v-if="end.later" class="gantt-end later" :style="{left: `${end.later.x}px`}"><span>{{ end.later.text }}</span></i>
    <i v-if="end.here" class="gantt-end" :style="{left: `${end.x}px`}" />
    <component :is="linked ? 'button' : 'span'" v-if="end.here || end.beyond" class="gantt-end-name" :class="{on: chained === end.id}" :type="linked ? 'button' : null" :aria-pressed="linked ? chained === end.id : null" :style="{right: `calc(100% - ${end.x}px)`}" :title="linked ? t('Show what decides this end') : null" @pointerdown.stop @click.stop="linked && $emit('chain', end.id)">{{ end.text }}{{ end.beyond ? ' →' : '' }}</component>
  </div>
</template>
