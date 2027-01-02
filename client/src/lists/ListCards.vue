<script>
// A list on a phone: its records as cards, its groups as headings that fold, in the order the table has them
// (ListView.vue, which reads the records and says what a tap does). In a long list every line is equally high, as the
// table's are (scrolling.js), so that only the cards in sight need to be there.
import { formatNumber } from '../server/moments.js'
import { device } from '../shared/device.js'
import { staggerOf } from '../shared/motion.js'
import { MOST } from './longlist.js'
import { noMenu } from './picking.js'
import { currencyOf } from '../shared/store.js'
import { totalText, totalledBy, wordsOfTotal } from './totals.js'
import { t } from '../shared/texts.js'
import CardTotals from './CardTotals.vue'
import RecordCard from './RecordCard.vue'
import RowButtons from './RowButtons.vue'

export default {
  name: 'ListCards',
  components: { CardTotals, RecordCard, RowButtons },
  // that are not drawn; buttons: each card's own, press(node, record) what one does; picks: whether a record can be picked at all; currencies: the one each of the sums is in (money.js)
  props: { rows: Array, card: Object, columns: Array, buttons: { type: Array, default: () => [] }, press: Function, above: Number, below: Number, selected: Object, lit: Object, picks: Boolean, picking: Boolean, sums: Object, currencies: Object },
  emits: ['open', 'group', 'more', 'pick', 'hold', 'letGo'],

  setup(props, { expose }) {
    expose({})
    const totalsOf = (sums, currencies = {}) => props.columns.filter((column) => totalledBy(column) && typeof sums[column.name] === 'number').map((column) => ({ name: column.name, label: column.label, words: wordsOfTotal(column), text: totalText(sums[column.name], column, currencyOf(currencies[column.name])) }))
    return { MOST, device, noMenu, formatNumber, staggerOf, totalsOf, t }
  },
}
</script>

<template>
  <div class="cards">
    <div v-if="above" :style="{height: `${above}px`}" aria-hidden="true" />
    <template v-for="(row, at) in rows" :key="row.key">
      <button v-if="row.kind === 'group'" class="cards-group" type="button" :aria-expanded="row.part.open" :style="{'--i': staggerOf(at), '--deep': row.part.group.depth}" @click="$emit('group', row.part)">
        <span class="cards-fold" :class="{open: row.part.open}" aria-hidden="true">›</span><b>{{ row.part.group.label }}</b><span class="cards-count">{{ formatNumber(row.part.group.count) }}</span>
        <span v-for="one in totalsOf(row.part.group.sums, row.part.group.currencies)" :key="one.name" class="cards-sum" :title="one.label"><span class="total-words">{{ one.words }}</span> {{ one.text }}</span>
      </button>
      <button v-else-if="row.kind === 'rest'" class="cards-group cards-rest" type="button" :style="{'--deep': row.part.rest.depth}" @click="$emit('more', row.part)">{{ t('Show more groups') }}</button>
      <p v-else-if="row.kind === 'more'" class="cards-more muted">{{ t('the first {0} of {1}', formatNumber(MOST), formatNumber(row.part.stretch.total)) }}</p>
      <div v-else-if="!row.record" class="coming list-card" aria-hidden="true"><div class="list-card-main"><i /><i /></div></div>
      <div v-else-if="row.record.gone" class="gone list-card muted">{{ t('This record is no longer here.') }}</div>
      <RecordCard
        v-else :card="card" :record="row.record" :ticks="picks && !device.touch" :picking="picking" :picked="selected.has(row.record.id)" :class="{lit: lit.has(row.record.id)}" :style="{'--i': staggerOf(at)}" @pick="$emit('pick', row.record.id)" @click="$emit('open', row.record)" @keyup.enter.self="$emit('open', row.record)"
        @pointerdown="picks && $emit('hold', {id: row.record.id, press: $event})" @pointerup="$emit('letGo')" @pointercancel="$emit('letGo')" @pointerleave="$emit('letGo')" @contextmenu="noMenu"
      >
        <RowButtons v-if="buttons.length" :buttons="buttons" :values="row.record" :press="(node) => press(node, row.record)" :disabled="picking" />
      </RecordCard>
    </template>
    <div v-if="below" :style="{height: `${below}px`}" aria-hidden="true" />
  </div>
  <CardTotals :totals="totalsOf(sums, currencies)" />
</template>
