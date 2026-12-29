<script>
// One total, as its measure reads; pressed, it opens the records behind it where it `opens` any.
import { showMeasure } from './measures.js'

export default {
  name: 'TotalCell',
  props: { measure: Object, value: Number, opens: Boolean },
  emits: ['open'],

  setup(_props, { expose }) {
    expose({})
    return { showMeasure }
  },
}
</script>

<template>
  <button v-if="opens && value !== undefined && value !== null" class="cell-link" type="button" @click="$emit('open')">{{ showMeasure(measure, value) }}</button>
  <template v-else>{{ showMeasure(measure, value) }}</template>
</template>
