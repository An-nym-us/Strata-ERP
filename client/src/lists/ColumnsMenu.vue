<script>
// The small button at the right end of a table's head: a list of the columns that may be left out, each ticked or not
// (shown-columns.js). Not there where the view has none, nor on a phone, which draws cards.
import { device } from '../shared/device.js'
import { t } from '../shared/texts.js'
import FieldMenu from '../charts/FieldMenu.vue'

export default {
  name: 'ColumnsMenu',
  components: { FieldMenu },
  props: { optional: Array, chosen: Array }, // as useShownColumns gives them
  emits: ['pick'],

  setup(_props, { expose }) {
    expose({})
    return { device, t }
  },
}
</script>

<template>
  <div v-if="optional.length && !device.phone" class="columns-menu">
    <FieldMenu :options="optional" :chosen="chosen" :title="t('Columns')" several quiet @pick="$emit('pick', $event)"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M2.5 3.5h11v9h-11zM6.2 3.5v9M9.8 3.5v9" fill="none" stroke="currentColor" stroke-width="1.3" stroke-linejoin="round" /></svg></FieldMenu>
  </div>
</template>
