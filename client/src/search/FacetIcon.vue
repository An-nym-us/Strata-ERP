<script>
// The small picture before a chip of the search field, which says what the chip does: it filters, it groups, it sets a time beside another, or it is a kept search.
const SHAPES = {
  filter: 'M2 3h12l-4.700 5.500V13L6.700 14V8.500z',
  group: 'M8 2l6.500 3.300L8 8.600 1.500 5.300zM3.100 7.600L8 10.100l4.900-2.500 1.600.8L8 11.700 1.500 8.400zM3.100 10.700L8 13.200l4.900-2.500 1.600.8L8 14.800 1.500 11.500z',
  compare: 'M2 7h3v7H2zM6.500 2h3v12h-3zM11 9h3v5h-3z',
  star: 'M8 1.800l1.900 4 4.300.6-3.100 3 .8 4.300L8 11.600l-3.900 2.100.8-4.300-3.100-3 4.300-.6z',
}
export default {
  name: 'FacetIcon',
  props: { kind: String },

  setup(_props, { expose }) {
    expose({})
    return { SHAPES }
  },
}
</script>

<template>
  <svg v-if="kind !== 'words'" class="facet-icon" viewBox="0 0 16 16" width="14" height="14" aria-hidden="true"><path :d="SHAPES[kind] || SHAPES.filter" fill="currentColor" /></svg>
</template>
