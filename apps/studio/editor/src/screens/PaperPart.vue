<script>
// One part of a printed document (partsOf in paper.js). What prints nothing for the record shown, or is kept off the paper by its
// condition, is pale here with its name: it would be nowhere to be clicked otherwise.
import { computed } from 'vue'
import { t } from '@client/shared/texts.js'

export default {
  name: 'PaperPart',
  props: { part: Object, looking: Boolean, nothing: String },

  // looking: as it is printed; nothing: what stands for a value there is none of
  setup(props, { expose }) {
    expose({})
    const facts = computed(() => (props.part.facts || []).filter((fact) => !props.looking || (!fact.empty && !fact.why)))
    return { facts, t }
  },
}
</script>

<template>
  <section class="st-paper-part" :class="[part.kind, {pale: part.empty || part.why}]" :data-part="part.at">
    <small v-if="part.why" class="st-why">{{ part.why }}</small>
    <template v-if="part.kind === 'facts' || part.kind === 'totals'">
      <div v-for="fact in facts" :key="fact.at" class="st-fact" :class="{pale: fact.empty || fact.why}" :data-part="fact.at"><b>{{ fact.label }}</b><span>{{ fact.text || nothing }}</span><small v-if="fact.why" class="st-why">{{ fact.why }}</small></div>
      <p v-if="!facts.length" class="st-why">{{ part.kind === 'totals' ? t('Totals: drag something here') : t('Facts: drag something here') }}</p>
    </template>
    <template v-else-if="part.kind === 'table'">
      <small v-if="!looking" class="st-why">{{ part.label }}</small>
      <table :data-part="part.listAt">
        <thead><tr><th v-for="column in part.columns" :key="column.at" :data-part="column.at" :class="{right: column.right}">{{ column.label }}</th></tr></thead>
        <tbody><tr v-for="(row, nth) in part.rows" :key="nth"><td v-for="(cell, at) in row" :key="at" :class="{right: part.columns[at].right}">{{ cell }}</td></tr>
          <tr v-if="part.empty"><td :colspan="part.columns.length || 1">{{ part.columns.length ? nothing : t('No column is left in it') }}</td></tr></tbody>
      </table>
      <small v-if="part.more" class="st-why">{{ t('and {0} more', part.more) }}</small>
    </template>
    <template v-else><b v-if="part.kind === 'text' && !part.bare">{{ part.label }}</b><p>{{ part.text || (part.bare ? part.label : nothing) }}</p></template>
  </section>
</template>
