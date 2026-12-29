<script>
// The compact card of one field's facts for debug mode: the rows field-facts.js works out from the field's
// description and the view's <field> attributes. It draws only what it is given and asks the server nothing.
import { computed } from 'vue'

import { fieldFacts } from './field-facts.js'

export default {
  name: 'FieldFacts',
  props: { field: { type: Object, required: true }, attrs: { type: Object, default: () => ({}) }, model: { type: String, default: '' } },

  setup(props, { expose }) {
    expose({})
    const rows = computed(() => fieldFacts(props.field, props.attrs, props.model))
    return { rows }
  },
}
</script>

<template>
  <dl v-if="rows.length" class="field-facts">
    <div v-for="row in rows" :key="row.key" class="field-facts-row">
      <dt>{{ row.label }}</dt>
      <dd>{{ row.value }}</dd>
    </div>
  </dl>
</template>
