<script>
// One part of a printed document (partsOf in paper.js). What prints nothing for the record shown, or is kept off the paper by its
// condition, is pale here with its name: it would be nowhere to be clicked otherwise.
import { computed } from 'vue'
import { t } from '@client/shared/texts.js'
import CodePicture from './CodePicture.vue'
import WordsPart from './WordsPart.vue'

export default {
  name: 'PaperPart',
  components: { CodePicture, WordsPart },
  props: { part: Object, looking: Boolean, nothing: String, paper: { type: Number, default: 210 } },

  // looking: as it is printed; nothing: what stands for a value there is none of; paper: how many millimetres wide the sheet is
  setup(props, { expose }) {
    expose({})
    const facts = computed(() => (props.part.facts || []).filter((fact) => !props.looking || (!fact.empty && !fact.why)))
    const columns = computed(() => (props.part.columns || []).map((column, nth) => ({ ...column, nth })).filter((column) => !props.looking || !column.pale))
    const share = computed(() => (props.part.code === 'qrcode' ? props.part.wide / (props.paper / 100) : 0)) // of the sheet's width, in hundredths
    return { facts, columns, share, t }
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
        <thead><tr><th v-for="column in columns" :key="column.at" :data-part="column.at" :class="{right: column.right, pale: column.pale}" :style="column.wide ? {width: `${column.wide}%`} : null">{{ column.label }}</th></tr></thead>
        <tbody>
          <template v-for="(row, line) in part.rows" :key="line">
            <tr v-if="part.heads[line]" class="st-together"><td :colspan="columns.length"><b>{{ part.heads[line] }}</b></td></tr>
            <tr><td v-for="column in columns" :key="column.at" :class="{right: column.right, pale: column.pale}"><CodePicture v-if="part.codes[line][column.nth]" :kind="part.codes[line][column.nth]" :text="row[column.nth]" /><template v-else>{{ row[column.nth] }}</template></td></tr>
          </template>
          <tr v-if="part.sums" class="st-sums"><td v-for="column in columns" :key="column.at" :class="{right: column.right}"><b>{{ part.sums[column.nth] }}</b></td></tr>
          <tr v-if="part.empty"><td :colspan="part.columns.length || 1">{{ part.columns.length ? nothing : t('No column is left in it') }}</td></tr></tbody>
      </table>
      <small v-if="part.more" class="st-why">{{ t('and {0} more', part.more) }}</small>
    </template>
    <WordsPart v-else-if="part.kind === 'words'" :part="part" :nothing="nothing" />
    <hr v-else-if="part.kind === 'line'" :style="part.color ? {borderColor: part.color} : null">
    <p v-else-if="part.kind === 'break'" class="st-break st-why">{{ t('A new page begins here') }}</p>
    <div v-else-if="part.code" :class="`side-${part.align || 'left'}`"><b v-if="part.code === 'barcode' && !part.bare">{{ part.label }}</b><CodePicture :kind="part.code" :text="part.text" :wide="share" /></div>
    <template v-else><b v-if="!part.bare">{{ part.label }}</b><p>{{ part.text || (part.bare ? part.label : nothing) }}</p></template>
    <small v-if="part.noCode && !looking" class="st-why">{{ part.noCode }}</small>
  </section>
</template>
