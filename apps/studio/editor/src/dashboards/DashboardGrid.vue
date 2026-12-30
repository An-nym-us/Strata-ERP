<script>
// The tiles of a dashboard on their grid of twelve columns: the reader's page and the editor's canvas alike. On something narrow they
// stand in two columns, numbers beside each other and all else across both, in the order they are read in.
import { computed } from 'vue'

import { staggerOf } from '@client/shared/motion.js'
import DashboardTile from './DashboardTile.vue'
import { partFor } from './chosen.js'

export default {
  name: 'DashboardGrid',
  components: { DashboardTile },
  // go: opens an address of the ERP, if there is one; lost: the ids of tiles that cannot be shown; filters, chosen: as chosen.js has them
  props: { items: Array, today: Number, menus: Array, go: { type: Function, default: null }, lost: { type: Array, default: () => [] }, filters: { type: Array, default: () => [] }, chosen: { type: Object, default: () => ({}) } },

  setup(props, { expose }) {
    expose({})
    const tiles = computed(() => props.items.map((tile, nth) => ({ tile, key: tile.id || nth, part: partFor(tile, props.filters, props.chosen) })).sort((one, other) => one.tile.row - other.tile.row || one.tile.col - other.tile.col))
    const placeOf = (tile, nth) => ({ '--col': tile.col, '--span': tile.span, '--row': tile.row, '--rows': tile.rows, '--i': staggerOf(nth, 45) })
    return { tiles, placeOf }
  },
}
</script>

<template>
  <div class="ds-board"><div class="ds-grid">
    <DashboardTile v-for="({tile, key, part}, nth) in tiles" :key="key" :tile="tile" :today="today" :menus="menus" :go="go" :is-lost="lost.includes(tile.id)" v-bind="part" :style="placeOf(tile, nth)" :data-tile="tile.id" />
  </div></div>
</template>
