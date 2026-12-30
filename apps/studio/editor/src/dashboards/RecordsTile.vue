<script>
// The first few records of a list, a line for each; a press opens one.
import { computed } from 'vue'

import { formatValue, isNumber } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { LISTED } from './reading.js'

export default {
  name: 'RecordsTile',
  props: { tile: Object, said: Object, lit: Object, canOpen: Boolean }, // lit: the ids of those that changed just now
  // open: { record: its id }, nothing for all of them
  emits: ['open'],

  setup(props, { expose }) {
    expose({})
    const textOf = (record, field) => (field.type === 'boolean' ? t(formatValue(record[field.name], field)) : formatValue(record[field.name], field, 'minute'))
    const isFull = computed(() => props.said.records.length >= (props.tile.most || LISTED))
    return { textOf, isFull, isNumber, t }
  },
}
</script>

<template>
  <p v-if="!said.records.length" class="ds-nothing">{{ t('Nothing here right now') }}</p>
  <div v-else class="ds-records">
    <table>
      <thead><tr><th v-for="field in said.columns" :key="field.name" scope="col" :class="{number: isNumber(field)}">{{ field.label }}</th></tr></thead>
      <tbody><tr v-for="record in said.records" :key="record.id" :class="{lit: lit.has(record.id), pressed: canOpen}" @click="$emit('open', {record: record.id})">
        <td v-for="(field, nth) in said.columns" :key="field.name" :class="{number: isNumber(field)}"><button v-if="canOpen && nth === 0" type="button" @click.stop="$emit('open', {record: record.id})">{{ textOf(record, field) || t('Open') }}</button><template v-else>{{ textOf(record, field) }}</template></td>
      </tr></tbody>
    </table>
    <button v-if="canOpen && isFull" type="button" class="ds-more" @click="$emit('open')">{{ t('Show all of them') }}</button>
  </div>
</template>
