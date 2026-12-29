<script>
// The + or - before a group of a pivot table: opens or closes it, or, under the last level, offers
// the fields to go on by.
import { t } from '../shared/texts.js'
import FieldMenu from './FieldMenu.vue'

export default {
  name: 'PivotOpen',
  components: { FieldMenu },
  props: { node: Object, last: Boolean, free: Array },
  emits: ['unfold', 'pick'],

  setup(_props, { expose }) {
    expose({})
    return { t }
  },
}
</script>

<template>
  <button v-if="!last" class="pivot-open" type="button" :aria-expanded="node.open" :aria-label="node.label" @click="$emit('unfold')">{{ node.open ? '−' : '+' }}</button>
  <FieldMenu v-else-if="free.length" :options="free" :title="t('Open by')" quiet @pick="(text) => $emit('pick', text)">+</FieldMenu>
</template>
