<script>
// The dashboard as it will look, with a sheet of glass over it: what is under the pointer is outlined, a click picks a tile, dragging
// moves it on the grid, and its edges resize it. The tiles are the ones readers get, with the numbers of whoever works on them. What is
// chosen above them is only a try: it is neither kept nor in the address.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, shallowReactive, watch } from 'vue'

import { state } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { glassPresses, takeUp } from '../kit/dragging.js'
import { COLUMNS } from '../kit/grid.js'
import { gridFrom, useGrid } from '../kit/on-grid.js'
import { useSide } from '../kit/own-side.js'
import DashboardFilters from './DashboardFilters.vue'
import DashboardGrid from './DashboardGrid.vue'
import { calledSo } from './choices.js'
import { startOf } from './chosen.js'
import { useFilters } from './filters.js'
import { useToday } from './today.js'

const ROW = 30 // pixels: a row nothing stands in (dashboard.css)

export default {
  name: 'DashboardCanvas',
  components: { DashboardFilters, DashboardGrid },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const paper = ref(null)
    const seen = shallowReactive({ on: null, tiles: [], over: null, landing: null, near: '' })

    // Where something is, counted from the corner of the paper.
    const boxOf = (element) => {
      const origin = paper.value.getBoundingClientRect()
      const { left, top, right, bottom } = element.getBoundingClientRect()
      return { left: left - origin.left, top: top - origin.top, right: right - origin.left, bottom: bottom - origin.top }
    }
    function measure() {
      const grid = paper.value && paper.value.querySelector('.ds-grid')
      if (!grid) {
        return
      }
      board.fromRight = getComputedStyle(grid).direction === 'rtl'
      seen.on = { id: 'grid', ...gridFrom(grid, { boxOf, fromRight: board.fromRight, usual: ROW }) }
      seen.tiles = [...grid.querySelectorAll('[data-tile]')].map((element) => ({ id: element.dataset.tile, box: boxOf(element) }))
    }
    const spotOf = (event) => {
      const origin = paper.value.getBoundingClientRect()
      return { x: event.clientX - origin.left, y: event.clientY - origin.top }
    }
    const covers = (box, spot) => spot.x >= box.left && spot.x <= box.right && spot.y >= box.top && spot.y <= box.bottom
    const tileAt = (spot) => [...seen.tiles].reverse().find((one) => covers(one.box, spot)) || null
    const placeOf = (box) => ({ left: `${box.left}px`, top: `${box.top}px`, width: `${box.right - box.left}px`, height: `${box.bottom - box.top}px` })

    // On a phone the tiles stand in two columns, in their order: nothing is put anywhere there.
    const isWide = computed(() => Boolean(seen.on) && seen.on.columns === COLUMNS)
    const { dragOf, holdOf, stretch } = useGrid({
      seen,
      gridAt: (spot) => (isWide.value && covers({ ...boxOf(paper.value) }, spot) ? seen.on : null),
      spotOf,
      scroller: () => paper.value.closest('.st-canvas'),
      // A new tile is asked about first, and stands where it was let go afterwards.
      put: (_, tile, from) => (tile.id ? board.place(tile, from) : (board.add(tile.type, { col: tile.col, row: tile.row }), true)),
    })
    board.dragTile = dragOf
    const point = (event) => (seen.over = tileAt(spotOf(event))?.box || null)
    const picked = () => board.tile
    const pick = (event) => {
      board.pick(tileAt(spotOf(event))?.id || '')
      return board.tile
    }
    const drag = (event, tile) => tile && isWide.value && takeUp(event, dragOf(tile, calledSo(tile), tile, holdOf(seen.on, tile, spotOf(event))))
    const { press, tap, hold } = glassPresses({ pick, drag, picked })
    const pull = (event, wide, high) => stretch(event, seen.on, board.tile, wide, high)
    const pickedBox = computed(() => seen.tiles.find((one) => one.id === board.picked)?.box || null)

    const today = useToday()
    const filters = useFilters(board)
    // The tiles are drawn once it is known what they follow: before that they would ask for all there is, and then once more.
    const isKnown = ref(false)
    watch(filters, () => (isKnown.value = true), { once: true })
    watch(() => [board.items, board.looking, isKnown.value], () => nextTick().then(measure))
    let watching = null
    onMounted(() => {
      watching = new ResizeObserver(() => nextTick().then(measure))
      watching.observe(paper.value)
    })
    onBeforeUnmount(() => {
      watching.disconnect()
      board.dragTile = null
    })
    const tried = ref({}) // what was chosen here, by the filters' ids
    const chosen = computed(() => Object.fromEntries(filters.value.map((filter) => [filter.id, tried.value[filter.id] ?? startOf(filter)])))
    const choose = ({ id, value }) => (tried.value = { ...tried.value, [id]: value })
    const clear = () => (tried.value = {})
    return { board, filters, isKnown, chosen, choose, clear, paper, seen, isWide, point, press, tap, hold, pull, pickedBox, placeOf, today, state, t }
  },
}
</script>

<template>
  <div class="ds-canvas">
    <h1 class="ds-name">{{ board.title }}</h1>
    <DashboardFilters v-if="filters.length" :filters="filters" :chosen="chosen" :items="board.items" :today="today" @choose="choose" @clear="clear" />
    <div ref="paper" class="ds-paper">
      <DashboardGrid v-if="isKnown" :items="board.items" :today="today" :menus="state.menus" :lost="board.lost" :filters="filters" :chosen="chosen" />
      <div v-if="!board.looking" class="st-glass" @pointermove="point" @pointerleave="seen.over = null" @pointerdown="press" @click="tap" @touchmove="hold">
        <div v-if="seen.near" class="st-columns" :style="placeOf({...seen.on.grid, top: 0, bottom: paper.offsetHeight})"><i v-for="at in 12" :key="at" /></div>
        <div v-if="seen.over" class="st-over" :style="placeOf(seen.over)" />
        <div v-if="pickedBox" class="st-picked" :class="{mirrored: board.fromRight, loose: isWide}" :style="placeOf(pickedBox)">
          <template v-if="isWide"><b class="e st-pull" :title="t('Pull to make it wider')" @pointerdown.stop.prevent="pull($event, true, false)" /><b class="s st-pull" :title="t('Pull to make it higher')" @pointerdown.stop.prevent="pull($event, false, true)" /><b class="se st-pull" @pointerdown.stop.prevent="pull($event, true, true)" /></template></div>
        <div v-if="seen.landing" class="st-cells" :style="placeOf(seen.landing.box)" />
      </div>
      <div v-if="!board.items.length" class="ds-blank"><b>{{ t('Nothing stands here yet') }}</b><p>{{ t('Drag a number, a chart or a list to this place, or click one.') }}</p><button type="button" class="main st-button" @click="board.tab = 'add'">{{ t('Show me what there is') }}</button></div>
    </div>
  </div>
</template>
