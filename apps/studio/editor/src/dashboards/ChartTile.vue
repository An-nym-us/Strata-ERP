<script>
// Bars, a line or a pie, drawn as the ERP's own charts are; a press on a part opens the records it stands for.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'

import { coloursOf, slicesOf } from '@client/charts/chart.js'
import { drawing } from '@client/charts/draw.js'
import { and } from '@client/shared/domain.js'
import { device } from '@client/shared/device.js'
import { t } from '@client/shared/texts.js'

export default {
  name: 'ChartTile',
  props: { tile: Object, said: Object, canOpen: Boolean },
  // open: { within: the conditions of the part, words: what it is called }
  emits: ['open'],

  setup(props, { emit, expose }) {
    expose({})
    const canvas = ref(null)
    const isPie = computed(() => props.said.chart.kind === 'pie')
    const shown = computed(() => {
      const { chart, xs, series } = props.said
      const parts = isPie.value ? slicesOf(xs) : series
      const field = isPie.value ? chart.x : chart.by
      const slots = field ? coloursOf(`${props.tile.model}/${field.name}`, parts.map((one) => one.key)) : [0]
      return { chart, xs, parts: parts.map((one, at) => ({ ...one, slot: slots[at] })), total: parts.reduce((sum, one) => sum + (one.total || 0), 0), off: [] }
    })
    const isEmpty = computed(() => !props.said.series.some((one) => one.values.some(Boolean)))
    const legend = computed(() => (isPie.value || shown.value.parts.length > 1 ? shown.value.parts : []))
    const colourOf = (one) => `var(--series-${one.slot < 0 ? 'rest' : one.slot + 1})`

    function openPart(at, seriesAt) {
      const { xs, parts } = shown.value
      const named = (isPie.value ? [parts[at]] : [xs[at], parts[seriesAt]]).filter((one) => one && one.domain.length)
      emit('open', { within: and(...named.map((one) => one.domain)), words: named.map((one) => one.label).join(' / ') })
    }
    let picture = null
    let isDrawnFor = false
    const draw = async () => {
      await nextTick()
      if (!picture || isDrawnFor !== props.canOpen) {
        picture?.clear()
        picture = drawing(props.canOpen && openPart)
        isDrawnFor = props.canOpen
      }
      if (canvas.value && !isEmpty.value) {
        picture.draw(canvas.value, shown.value)
      } else {
        picture.clear()
      }
    }
    watch(() => [props.said, props.canOpen, device.phone], draw)
    // The colours of a picture are fixed when it is drawn: with light and dark they are others.
    const looks = typeof MutationObserver === 'function' ? new MutationObserver(draw) : null
    onMounted(() => {
      looks?.observe(document.documentElement, { attributes: true, attributeFilter: ['data-theme'] })
      return draw()
    })
    onBeforeUnmount(() => {
      looks?.disconnect()
      picture?.clear()
      picture = { clear() {}, draw() {} } // a drawing that waited for its place comes too late
    })
    // For who does not see the picture; what nothing can be said of (null) is left out.
    const words = computed(() => shown.value.xs.filter((one) => one.total !== null).map((one) => `${one.label}: ${one.total}`).join(', '))
    return { canvas, isEmpty, legend, colourOf, words, t }
  },
}
</script>

<template>
  <p v-if="isEmpty" class="ds-nothing">{{ t('Nothing here right now') }}</p>
  <div v-else class="ds-chart">
    <div class="ds-drawing"><canvas ref="canvas" role="img" :aria-label="words" /></div>
    <ul v-if="legend.length" class="ds-legend"><li v-for="one in legend" :key="one.key"><i :style="{background: colourOf(one)}" />{{ one.label }}</li></ul>
    <small v-if="said.cut" class="ds-cut">{{ said.cut === 'dates' ? t('Only the latest are shown.') : t('Only the largest are shown.') }}</small>
  </div>
</template>
