<script>
// What waits for what in a Gantt chart: an arrow from the end of one bar to the start of the other, which follows them while
// they slide; between the outlines of the forecast one of its own, dashed. A press on an arrow takes the link away.
import { computed, inject } from 'vue'

import { placeIn } from './timeline.js'
import { t } from '../shared/texts.js'

export default {
  name: 'GanttArrows',
  // places: id -> { bar, y }, the first bar of each record and the height of its middle; line: the one being drawn, or null
  props: { places: Object, ghosts: Object, chain: Object, line: Object, tall: Number },

  setup(props, { expose }) {
    expose({})
    const { moving, drag, window, width, sizes, parts, mayLink, link } = inject('gantt')
    const curve = (one, y1, other, y2) => {
      const [x1, x2] = [one.left + one.width, other.left]
      const bend = Math.max(18, Math.abs(x2 - x1) / 3)
      return `M${x1} ${y1}C${x1 + bend} ${y1} ${x2 - bend} ${y2} ${x2 - 5} ${y2}`
    }
    const at = (place, spans) => {
      const span = spans.get(place.bar.event.id)
      return span ? placeIn(window.value, width.value, span, sizes.least) : place.bar.away ? null : place.bar
    }
    const pairs = computed(() => {
      const out = []
      for (const [id, to] of props.places) {
        for (const before of (parts.before && to.bar.event.record[parts.before]) || []) {
          const from = props.places.get(before)
          if (from) {
            out.push({ key: `${before}-${id}`, from: before, to: id, one: from, other: to })
          }
        }
      }
      return out
    })
    const drawn = (spans, wanted) =>
      pairs.value.filter(wanted).flatMap((pair) => {
        const [one, other] = [at(pair.one, spans), at(pair.other, spans)]
        if (!one || !other) {
          return []
        }
        const [first, then] = [spans.get(pair.from) || pair.one.bar.event, spans.get(pair.to) || pair.other.bar.event]
        return [{ ...pair, broken: then.start < first.stop, chained: props.chain.has(pair.from) && props.chain.has(pair.to), path: curve(one, pair.one.y, other, pair.other.y) }]
      })
    const arrows = computed(() => drawn(moving, () => true))
    const pushed = computed(() => (drag.id ? [] : drawn(props.ghosts, (pair) => props.ghosts.has(pair.to) && (!props.chain.size || props.chain.has(pair.to)))))
    const nameHere = (id) => props.places.get(id).bar.event.record.name || `#${id}`
    return { arrows, pushed, mayLink, link, nameHere, t }
  },
}
</script>

<template>
  <svg v-if="pushed.length" class="gantt-arrows under" :height="tall"><path v-for="arrow in pushed" :key="arrow.key" class="gantt-pushed" :d="arrow.path" marker-end="url(#gantt-tip)" /></svg>
  <svg v-if="arrows.length || pushed.length || line" class="gantt-arrows" :height="tall">
    <defs><marker id="gantt-tip" viewBox="0 0 8 8" refX="5" refY="4" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 8 4 0 8z" fill="context-stroke" /></marker></defs>
    <g v-for="arrow in arrows" :key="arrow.key" class="gantt-arrow" :class="{broken: arrow.broken, chained: arrow.chained}">
      <path class="reach" :d="arrow.path" @click.stop="mayLink && link(arrow.from, arrow.to, 'remove')"><title>{{ nameHere(arrow.from) }} → {{ nameHere(arrow.to) }}{{ mayLink ? `\n${t('Press to take the link away')}` : '' }}</title></path>
      <path :d="arrow.path" marker-end="url(#gantt-tip)" />
    </g>
    <path v-if="line" class="gantt-line-new" :d="line.path" marker-end="url(#gantt-tip)" />
  </svg>
</template>
