<script>
// How many records a view is about, counting to the new number when it changes. With `more` there
// are more than that: a click asks for all of them to be counted (`all`).
import { formatNumber } from '../server/moments.js'
import { t } from '../shared/texts.js'
import CountUp from '../shared/CountUp.vue'

export default {
  name: 'RecordCount',
  components: { CountUp },
  props: { count: Number, more: Boolean, action: Object },
  emits: ['all'],

  setup(_props, { expose }) {
    expose({})
    return { formatNumber, t }
  },
}
</script>

<template>
  <button v-if="more" class="count-more" type="button" :title="t('Count them all')" @click="$emit('all')">{{ formatNumber(count) }}+</button>
  <CountUp v-else :value="count" :show="formatNumber" arrive :place="`count/${action.id}`" />
</template>
