<script>
// The table of a record's own facts for debug mode: the rows record-facts.js works out from the record and
// the screen's field descriptions, with a search over names and values and a button that copies one value.
import { computed, onBeforeUnmount, ref } from 'vue'

import { matchingFacts, recordFacts } from './record-facts.js'
import { t } from '../shared/texts.js'

export default {
  name: 'RecordFacts',
  props: { record: { type: Object, required: true }, fields: { type: Object, default: () => ({}) } },

  setup(props, { expose }) {
    expose({})
    const typed = ref('')
    const copied = ref('')
    let timer = 0
    const rows = computed(() => recordFacts(props.record, props.fields))
    const shown = computed(() => matchingFacts(rows.value, typed.value))
    const copy = async (row) => {
      try {
        await navigator.clipboard.writeText(row.value)
        copied.value = row.name
        clearTimeout(timer)
        timer = setTimeout(() => (copied.value = ''), 1600)
      } catch {
        // no clipboard here (an old browser, a page not served safely): the value stays selectable
      }
    }
    onBeforeUnmount(() => clearTimeout(timer))
    return { t, typed, copied, shown, rows, copy }
  },
}
</script>

<template>
  <section class="record-facts">
    <div class="record-facts-bar">
      <input v-model="typed" class="f-input record-facts-search" type="search" :placeholder="t('Search...')" :aria-label="t('Search names and values')">
    </div>
    <div class="record-facts-sheet">
      <table class="record-facts-table">
        <thead>
          <tr>
            <th>{{ t('Name') }}</th>
            <th>{{ t('Type') }}</th>
            <th>{{ t('Value') }}</th>
            <th><span class="sr">{{ t('Copy') }}</span></th>
          </tr>
        </thead>
        <tbody>
          <tr v-for="row in shown" :key="row.name">
            <td><code>{{ row.name }}</code></td>
            <td class="muted">{{ row.type }}</td>
            <td class="record-facts-value"><code>{{ row.value }}</code></td>
            <td class="record-facts-act"><button class="btn quiet record-facts-copy" type="button" :aria-label="t('Copy {0}', row.name)" :title="t('Copy {0}', row.name)" @click="copy(row)">{{ copied === row.name ? t('Copied') : t('Copy') }}</button></td>
          </tr>
        </tbody>
      </table>
      <p v-if="!shown.length" class="muted record-facts-none">{{ rows.length ? t('No values match the search.') : t('This record holds no values.') }}</p>
    </div>
  </section>
</template>
