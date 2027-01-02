<script>
// The row of a list that is being typed in (rowediting.js): its cells are fields like those of a
// form, working on the row's values. A field that is only read stays drawn as the list draws it, and the row's buttons
// (views.js rowCells) come back with the row once it is saved.
import { onMounted, ref } from 'vue'

import { cellLook, widthOf } from './cut-text.js'
import { isCellEmpty } from '../views/views.js'
import { rowForm } from './rowediting.js'
import FieldValue from '../fields/FieldValue.vue'
import FieldWidget from '../fields/FieldWidget.vue'

const REACHED = 'input:not([disabled]), select:not([disabled]), textarea:not([disabled]), button[role="switch"]:not([disabled])'

export default {
  name: 'RowEditor',
  components: { FieldValue, FieldWidget },
  props: { editing: Object, cells: Array, fields: Object, model: String },

  setup(props, { expose }) {
    expose({})
    const goOn = (at) => props.editing.next(at)
    const discard = () => props.editing.discard()
    const { now, drawnOnly } = rowForm(props)
    const root = ref(null)
    const boxes = () => [...root.value.querySelectorAll(REACHED)]
    // The column the caret is in, for the row that follows.
    const columnOf = (element) => Math.max(0, [...root.value.children].indexOf(element.closest('td')) - 1)
    const enter = (event) => {
      if (event.target.tagName === 'TEXTAREA' && !event.ctrlKey) {
        return
      }
      event.preventDefault()
      const at = columnOf(event.target)
      event.target.blur() // the box says what was typed in it, and the model answers, before the row is saved
      goOn(at)
    }
    // Tab off the last box goes on to the next row, as Enter does.
    const tab = (event) => {
      if (event.target === boxes().pop()) {
        event.preventDefault()
        event.target.blur()
        goOn(0)
      }
    }
    onMounted(() => {
      const cell = root.value.children[now.at + 1]
      const box = (cell && cell.querySelector(REACHED)) || boxes()[0]
      if (box) {
        box.focus()
      }
    })
    return { isCellEmpty, now, root, drawnOnly, enter, tab, discard, cellLook, widthOf }
  },
}
</script>

<template>
  <tr ref="root" class="row-editing" :class="{busy: now.busy}" @keydown.enter="enter" @keydown.tab.exact="tab" @keydown.esc="discard">
    <td class="check" aria-hidden="true">✎</td>
    <template v-for="{key, column} in cells" :key="key">
      <td v-if="column" :class="cellLook(column.field)" :style="widthOf(column)">
        <template v-if="!isCellEmpty(column, now.values)">
          <div v-if="drawnOnly(column)" class="one-line"><FieldValue :field="column.field" :attrs="column.node.attrs" :value="now.values[column.name]" :record="now.values" /></div>
          <FieldWidget v-else :node="column.node" />
        </template>
      </td>
      <td v-else class="row-act" />
    </template>
  </tr>
</template>
