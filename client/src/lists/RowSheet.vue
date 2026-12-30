<script>
// The record of a list that is typed in where it stands (rowediting.js), on a phone: a sheet with a field under
// each other for every column, where a computer types in the row itself (RowEditor.vue). Closing the sheet saves, as
// going off the row does; what cannot be saved keeps it open.
import { rowForm } from './rowediting.js'
import { t } from '../shared/texts.js'
import { isCellEmpty } from '../views/views.js'
import DialogBox from '../shared/DialogBox.vue'
import LineFields from '../forms/LineFields.vue'

export default {
  name: 'RowSheet',
  components: { DialogBox, LineFields },
  props: { editing: Object, columns: Array, fields: Object, model: String },

  setup(props, { expose }) {
    expose({})
    const { now, drawnOnly } = rowForm(props)
    return { isCellEmpty, now, drawnOnly, t }
  },
}
</script>

<template>
  <DialogBox :title="now.id ? now.original.name || now.original.display_name || t('Edit') : t('New')" :busy="now.busy" @close="editing.leave()">
    <LineFields :columns="columns.filter((column) => !isCellEmpty(column, now.values))" :values="now.values" :drawn-only="drawnOnly" />
    <template #foot><button class="btn" type="button" :disabled="now.busy" @click="editing.discard()">{{ t('Discard') }}</button><button class="btn primary" type="button" :disabled="now.busy" @click="editing.leave()">{{ t('Save') }}</button></template>
  </DialogBox>
</template>
