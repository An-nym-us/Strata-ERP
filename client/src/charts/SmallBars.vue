<script>
// The small chart on a card (widget="dashboard_graph"): a few bars out of a field that holds a list of
// { label, value, tone }. The server worked the numbers out; what is no number is left out. A tone (info, success, warning,
// danger) marks a bar that means something, "late": its label says so as well, never the colour alone.
import { computed } from 'vue'

import { formatNumber } from '../server/moments.js'

const MOST = 31 // a card is narrow: a bar for each day of a month at the most
const TONES = ['info', 'success', 'warning', 'danger']

export default {
  name: 'SmallBars',
  props: { value: null, label: String },

  setup(props, { expose }) {
    expose({})
    const bars = computed(() => {
      const given = (Array.isArray(props.value) ? props.value : []).filter((one) => one && Number.isFinite(one.value)).slice(0, MOST)
      const lowest = Math.min(0, ...given.map((one) => one.value))
      const range = Math.max(0, ...given.map((one) => one.value)) - lowest || 1
      return given.map((one) => ({
        label: String(one.label ?? ''),
        said: [one.label, formatNumber(one.value, Number.isInteger(one.value) ? 0 : 2)].filter(Boolean).join(': '),
        tone: TONES.includes(one.tone) ? one.tone : '',
        height: (Math.abs(one.value) / range) * 100,
        bottom: ((Math.min(one.value, 0) - lowest) / range) * 100,
      }))
    })
    return { bars }
  },
}
</script>

<template>
  <span v-if="bars.length" class="small-bars" role="img" :aria-label="[label, ...bars.map((bar) => bar.said)].join('; ')">
    <span v-for="(bar, at) in bars" :key="at" class="small-bar" :title="bar.said">
      <span class="small-bar-room"><i :class="bar.tone || null" :style="{height: `${bar.height}%`, bottom: `${bar.bottom}%`}" /></span>
      <small v-if="bars.length <= 7">{{ bar.label }}</small>
    </span>
  </span>
</template>
