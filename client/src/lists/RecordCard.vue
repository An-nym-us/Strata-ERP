<script>
// One record on a phone, as a card: in a list, and a line inside a form. What stands where on it is worked out once for
// the whole list (card-fields.js). Nothing on it is changed by a tap but what is tapped for: a tap opens the record.
import { saysNothing } from '../shared/format.js'
import { pillTone } from '../shared/states.js'
import { nameOf } from '../shared/store.js'
import { dayAttrs } from './card-fields.js'
import { textOfValue } from '../fields/looks.js'
import { t } from '../shared/texts.js'
import { isCellEmpty } from '../views/views.js'
import FieldValue from '../fields/FieldValue.vue'

// A face alone says little: one person has their name beside it, several are told apart by their faces.
const personOf = ({ field, node }, value) => (node.attrs.widget === 'many2one_avatar_user' ? value.name : node.attrs.widget === 'many2many_avatar_user' && value.length === 1 ? nameOf(field.model, value[0]) : '')

export default {
  name: 'RecordCard',
  components: { FieldValue },
  // the tick itself, which shows on the card they are at
  props: { card: Object, record: Object, picking: Boolean, picked: Boolean, ticks: Boolean },
  emits: ['pick'],

  setup(props, { expose }) {
    expose({})
    const saysThat = (column) => Boolean(column) && !isCellEmpty(column, props.record) // the view shows it of this record
    return { dayAttrs, personOf, pillTone, saysNothing, saysThat, t, textOfValue }
  },
}
</script>

<template>
  <article class="list-card" :class="{picked, picking}" tabindex="0">
    <button v-if="ticks" class="list-card-tick" type="button" role="checkbox" :aria-checked="picked" :aria-label="t('Select')" @click.stop="$emit('pick')">✓</button>
    <span v-else-if="picking" class="list-card-tick" role="checkbox" :aria-checked="picked" :aria-label="t('Select')">✓</span>
    <FieldValue v-if="saysThat(card.picture)" class="list-card-picture" :field="card.picture.field" :attrs="card.picture.node.attrs" :value="record[card.picture.name]" :record="record" />
    <div class="list-card-main">
      <b class="list-card-title"><FieldValue v-if="card.title" :field="card.title.field" :attrs="card.title.node.attrs" :value="record[card.title.name]" :record="record" /></b>
      <template v-for="{column, label} in card.facts" :key="column.name">
        <span v-if="saysThat(column) && !saysNothing(record[column.name])" class="list-card-fact"><span v-if="label" class="list-card-label">{{ label }}</span><template v-if="column.field.type !== 'boolean'"><FieldValue :field="column.field" :attrs="dayAttrs(column)" :value="record[column.name]" :record="record" /><span v-if="personOf(column, record[column.name])" class="list-card-person">{{ personOf(column, record[column.name]) }}</span></template><template v-else> ✓</template></span>
      </template>
    </div>
    <div v-if="card.amount || card.day || card.state" class="list-card-side">
      <span v-if="saysThat(card.amount)" class="list-card-amount"><span v-if="card.amountLabel" class="list-card-label">{{ card.amountLabel }}</span><FieldValue :field="card.amount.field" :attrs="card.amount.node.attrs" :value="record[card.amount.name]" :record="record" /></span>
      <span v-if="saysThat(card.day) && !saysNothing(record[card.day.name])" class="list-card-day"><FieldValue :field="card.day.field" :attrs="dayAttrs(card.day)" :value="record[card.day.name]" :record="record" /></span>
      <span v-if="saysThat(card.state) && !saysNothing(record[card.state.name])" class="pill" :class="pillTone(card.state.node.attrs, record[card.state.name], record)">{{ textOfValue(record[card.state.name], card.state.field, card.state.node.attrs, record) }}</span>
    </div>
    <slot />
  </article>
</template>
