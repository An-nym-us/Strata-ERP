<script>
// The panel for the lines of a table on a printed document: what they go by, and under what they stand together. Both are said of the list
// in the table, which nobody picks by itself.
import { computed } from 'vue'

import { isMany } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import { calledAlong, isPrinted, listOf } from './paper.js'
import { MOST_ORDERS, orderAs, orderOf } from './paperlooks.js'
import { usePaperPart } from './paperpart.js'

export default {
  name: 'PaperLines',
  components: { PanelPart, PanelPick },

  setup(_props, { expose }) {
    expose({})
    const { screen, documents, node, withSet } = usePaperPart()
    const list = computed(() => listOf(node.value))
    const setOfList = (attribute, value) => {
      const home = screen.homeOf(list.value)
      screen.change((changes) => withSet(changes, home, attribute, value))
    }
    const fields = computed(() => documents.fieldsIn(node.value))
    const order = computed(() => orderOf(list.value.attrs.default_order))
    const group = computed(() => list.value.attrs.default_group_by || '')
    // What the lines can go by, and what they do go by though it would not be offered.
    const choices = computed(() => {
      const fit = Object.values(fields.value).filter((field) => isPrinted(field) && !isMany(field) && field.searchable).sort((one, other) => one.label.localeCompare(other.label)).map((field) => [field.name, field.label])
      const named = [...order.value.map(({ name }) => name), group.value].filter((name) => name && !fit.some(([known]) => known === name))
      return [...fit, ...[...new Set(named)].map((name) => [name, calledAlong(name, fields.value)])]
    })
    // One question more than there are answers, until there are enough.
    const asked = computed(() => [...order.value, { name: '', down: false }].slice(0, MOST_ORDERS))
    const setOrder = (nth, more) => {
      const next = asked.value.map((one, at) => (at === nth ? { ...one, ...more } : one)).filter(({ name }) => name)
      setOfList('default_order', orderAs(next.filter((one, at) => next.findIndex((other) => other.name === one.name) === at)))
    }
    const WAYS = [['', t('The smallest first')], ['down', t('The greatest first')]]
    const orNone = (words) => [['', words], ...choices.value]
    return { asked, setOrder, group, setOfList, orNone, WAYS, t }
  },
}
</script>

<template>
  <PanelPart :title="t('The lines')" :folded="!group && !asked[0].name">
    <template v-for="(one, nth) in asked" :key="nth">
      <PanelPick :label="nth ? t('And where that is the same, by') : t('In the order of')" :model-value="one.name" :choices="orNone(nth ? t('Nothing more') : t('As they stand in the record'))" listed @update:model-value="setOrder(nth, {name: $event})" />
      <PanelPick v-if="one.name" :label="t('From where')" :model-value="one.down ? 'down' : ''" :choices="WAYS" @update:model-value="setOrder(nth, {down: $event === 'down'})" />
    </template>
    <PanelPick :label="t('Together under')" :model-value="group" :choices="orNone(t('Nothing'))" listed :hint="t('Lines with the same in it stand together under a line that says it, and sums are made for each of them as well.')" @update:model-value="setOfList('default_group_by', $event)" />
  </PanelPart>
</template>
