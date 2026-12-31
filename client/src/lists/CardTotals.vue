<script>
// The totals under records drawn as cards on a phone, a line for each column that has one: of a list (ListCards.vue) and of the
// lines inside a form (X2manyList.vue). `totals`: [{ name, label: the column's, words: what the view calls its total, text }].
export default {
  name: 'CardTotals',
  props: { totals: Array },

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <dl v-if="totals.length" class="cards-totals"><template v-for="one in totals" :key="one.name"><dt>{{ one.label }} <span class="total-words">{{ one.words }}</span></dt><dd>{{ one.text }}</dd></template></dl>
</template>
