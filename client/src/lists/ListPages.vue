<script>
// The buttons that go through a list: to its start, a page back, a page on, to its end. Beside the count on a computer, after
// the last card on a phone.
import { t } from '../shared/texts.js'

export default {
  name: 'ListPages',
  props: { prev: Boolean, next: Boolean, short: Boolean }, // short: no way to the ends
  emits: ['start', 'turn', 'end'],

  setup(_props, { expose }) {
    expose({})
    return { t }
  },
}
</script>

<template>
  <button v-if="!short" class="btn icon" type="button" :aria-label="t('To the start')" :title="t('To the start')" @click="$emit('start')">⇤</button>
  <button class="btn icon" type="button" :disabled="!prev" :aria-label="t('Previous page')" @click="$emit('turn', -1)">‹</button>
  <button class="btn icon" type="button" :disabled="!next" :aria-label="t('Next page')" @click="$emit('turn', 1)">›</button>
  <button v-if="!short" class="btn icon" type="button" :aria-label="t('To the end')" :title="t('To the end')" @click="$emit('end')">⇥</button>
</template>
