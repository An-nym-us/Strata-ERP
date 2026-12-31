<script>
// The columns of a line one under the other, each with its label over it: what a phone's sheet for one line holds, of a list
// typed in where it stands (RowSheet.vue) and of the lines inside a form (X2manyRow.vue). The form its fields work on is
// the one its owner provides. drawnOnly(column): shown as the list shows it, not typed in. `lacking`: the column still to be
// filled in, which is marked.
import FieldValue from '../fields/FieldValue.vue'
import FieldWidget from '../fields/FieldWidget.vue'

export default {
  name: 'LineFields',

  components: {
    FieldValue,

    get FieldWidget() {
      return FieldWidget // each draws the other: it is there once both are read
    },
  },

  props: { columns: Array, values: Object, lacking: String, drawnOnly: { type: Function, default: () => false } },

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <div class="g-leaf">
    <template v-for="column in columns" :key="column.name">
      <label class="f-label">{{ column.label }}</label>
      <div class="f-value" :class="{lacking: lacking === column.name}">
        <span v-if="drawnOnly(column)" class="f-read"><FieldValue :field="column.field" :attrs="column.node.attrs" :value="values[column.name]" :record="values" /></span>
        <FieldWidget v-else :node="column.node" />
      </div>
    </template>
  </div>
</template>
