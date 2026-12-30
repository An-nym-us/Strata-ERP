<script>
// The line above a calendar and a Gantt chart: back and forth in time, how closely one looks, what
// the colours stand for, and what is said about the records. `times` is what useTimes gives.
import { computed } from 'vue'

import { formatNumber } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { scaleName, windowName } from './timeline.js'
import { givenForLife } from '../shared/for-life.js'
import FieldMenu from '../charts/FieldMenu.vue'

const MANY = 14 // colours explained before the rest are only counted

export default {
  name: 'TimeBar',
  components: { FieldMenu },
  props: { times: Object },

  setup(props, { expose }) {
    expose({})
    const { data, legend, scale, window, scales, today, step, openLoose, colours, tint, keep, look, zoom, putOut, tooMany } = givenForLife(props, 'times').times
    const title = computed(() => windowName(scale.value, window.value))
    const explained = computed(() => legend.value.slice(0, MANY))
    const closest = computed(() => scales.indexOf(scale.value) === scales.length - 1)
    const colourOf = computed(() => (props.times.tint.value && props.times.fields[props.times.tint.value]) || null)
    const unnamed = computed(() => legend.value.length - explained.value.length)
    return { data, legend, scale, scales, today, step, openLoose, colours, tint, keep, look, zoom, putOut, tooMany, title, explained, closest, colourOf, unnamed, scaleName, formatNumber, t }
  },
}
</script>

<template>
  <div class="time-bar">
    <button class="btn" type="button" @click="today">{{ t('Today') }}</button>
    <span class="kinds" role="group">
      <button class="kind" type="button" :title="t('Earlier')" :aria-label="t('Earlier')" @click="step(-1)">‹</button>
      <button class="kind" type="button" :title="t('Later')" :aria-label="t('Later')" @click="step(1)">›</button>
    </span>
    <h2 class="time-title" aria-live="polite">{{ title }}</h2>
    <span class="chart-tools">
      <button v-if="data.loose" class="btn quiet" type="button" @click="openLoose">{{ t('{0} without dates', formatNumber(data.loose)) }}</button>
      <slot />
      <FieldMenu :options="colours" :chosen="tint ? [tint] : []" :none="t('None')" @pick="(name) => keep('tint', name || '-')"><span class="muted">{{ t('Colour') }}</span> {{ colourOf ? colourOf.label : t('None') }} ▾</FieldMenu>
      <span class="kinds" role="group">
        <button v-for="one in scales" :key="one" class="kind word" :class="{on: one === scale}" type="button" :aria-pressed="one === scale" @click="look(one)">{{ scaleName(one) }}</button>
      </span>
      <span class="kinds" role="group">
        <button class="kind" type="button" :title="t('Wider')" :aria-label="t('Wider')" :disabled="scale === scales[0]" @click="zoom(-1)">−</button>
        <button class="kind" type="button" :title="t('Closer')" :aria-label="t('Closer')" :disabled="closest" @click="zoom(1)">+</button>
      </span>
    </span>
  </div>
  <ul v-if="explained.length > 1" class="legend time-legend">
    <li v-for="one in explained" :key="one.key"><button type="button" :class="{off: data.off.includes(one.key)}" :aria-pressed="!data.off.includes(one.key)" @click="putOut(one.key)"><i class="tint-mark" :class="`tint-${one.tint}`" /><span class="legend-name">{{ one.label }}</span></button></li>
    <li v-if="unnamed > 0" class="muted">+{{ unnamed }}</li>
  </ul>
  <p v-if="tooMany" class="chart-note muted">{{ tooMany }}</p>
</template>
