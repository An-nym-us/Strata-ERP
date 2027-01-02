<script>
// How far something is, as a bar that fills with the number beside it: <field name="..." widget="progressbar"/>. Where it may be
// changed, the number stands in a box.
import { computed } from 'vue'

import { fullAt, progressOf, shortNumber, typedNumber } from './shares.js'

export default {
  name: 'ProgressBar',
  // most: the number at which the bar is full, 100 unless said
  props: { value: Number, most: Number, label: String, editable: Boolean },
  emits: ['edit'],

  setup(props, { emit, expose }) {
    expose({})
    const progress = computed(() => progressOf(props.value, props.most))
    const full = computed(() => fullAt(props.most))
    // Where the bar stands, for who hears it: never outside its ends, and nothing where there is no number.
    const stands = computed(() => (progress.value.text ? Math.min(Math.max(props.value, 0), full.value) : null))
    const number = computed(() => shortNumber(props.value))
    // What is typed and is no number leaves the old one, and its text comes back.
    const typed = (event) => {
      const next = typedNumber(event.target.value)
      event.target.value = next === null ? number.value : shortNumber(next)
      if (next !== null) {
        emit('edit', next)
      }
    }
    return { progress, full, stands, number, typed }
  },
}
</script>

<template>
  <span class="progress-line">
    <span class="progress-track" role="progressbar" :aria-label="label" aria-valuemin="0" :aria-valuemax="full" :aria-valuenow="stands" :aria-valuetext="progress.text || null"><i :style="{width: `${progress.share * 100}%`}" /></span>
    <input v-if="editable" class="f-input num" type="text" inputmode="decimal" autocomplete="off" :value="number" :aria-label="label" @click.stop @change="typed">
    <span v-else class="progress-said" aria-hidden="true">{{ progress.text }}</span>
  </span>
</template>
