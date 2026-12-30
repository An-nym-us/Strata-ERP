<script>
// The cells of a table: its first line is the heads.
import { computed } from 'vue'
import { StudioIcon, t } from 'studio-kit'

const MOST_COLUMNS = 8
const MOST_LINES = 40

export default {
  name: 'TableCells',
  components: { StudioIcon },
  props: { label: String, modelValue: Array },
  emits: ['edit'],

  setup(props, { emit, expose }) {
    expose({})
    const columns = computed(() => Math.max(1, ...props.modelValue.map((line) => line.cells.length)))
    const cellsOf = (line) => Array.from({ length: columns.value }, (_, at) => line.cells[at] || '')
    const put = (change, key = '') => emit('edit', { lines: props.modelValue.map((line, at) => ({ cells: change(cellsOf(line), at) })), key })
    const type = (at, column, said) => put((cells, line) => (line === at ? cells.map((cell, nth) => (nth === column ? said : cell)) : cells), `cell ${at} ${column}`)
    const addColumn = () => put((cells) => [...cells, ''])
    const removeColumn = (column) => put((cells) => cells.filter((_, nth) => nth !== column))
    const addLine = () => emit('edit', { lines: [...props.modelValue, { cells: Array(columns.value).fill('') }] })
    const removeLine = (at) => emit('edit', { lines: props.modelValue.filter((_, nth) => nth !== at) })
    return { columns, cellsOf, type, addColumn, removeColumn, addLine, removeLine, MOST_COLUMNS, MOST_LINES, t }
  },
}
</script>

<template>
  <fieldset class="ws-lines"><legend class="st-label">{{ label }}</legend>
    <div class="ws-cells" :style="{gridTemplateColumns: `repeat(${columns}, minmax(56px, 1fr)) 26px`}">
      <template v-for="(line, at) in modelValue" :key="at"><input v-for="(cell, column) in cellsOf(line)" :key="column" type="text" :value="cell" :aria-label="t('Line {0}, column {1}', at + 1, column + 1)" @input="type(at, column, $event.target.value)"><button type="button" :title="t('Remove this line')" @click="removeLine(at)"><StudioIcon name="x" :size="14" /></button></template>
      <template v-if="columns > 1"><button v-for="column in columns" :key="column" type="button" :title="t('Remove this column')" @click="removeColumn(column - 1)"><StudioIcon name="x" :size="14" /></button><i /></template>
    </div>
    <p class="st-hint">{{ t('Write + for a tick and - for none.') }}</p>
    <div class="ws-buttons"><button type="button" class="st-button" :disabled="modelValue.length >= MOST_LINES" @click="addLine"><StudioIcon name="plus" />{{ t('Line') }}</button><button type="button" class="st-button" :disabled="columns >= MOST_COLUMNS" @click="addColumn"><StudioIcon name="plus" />{{ t('Column') }}</button></div>
  </fieldset>
</template>
