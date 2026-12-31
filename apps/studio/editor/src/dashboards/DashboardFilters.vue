<script>
// What can be chosen for a whole dashboard, in one row under its name: a button for each, with arrows to the time before and after beside a
// time. It says `choose` with { id, value }, a filter and what is chosen by it (chosen.js), and `clear`, and keeps nothing itself.
import { computed, defineAsyncComponent, ref, watch } from 'vue'

import { t } from '@client/shared/texts.js'
import { startOf, wordsFor } from './chosen.js'
import { same } from '../kit/written.js'
import { canMove, movedBy } from './periods.js'

export default {
  name: 'DashboardFilters',
  components: { FilterWindow: defineAsyncComponent(() => import('./FilterWindow.vue')) }, // fetched when something is chosen for the first time
  // filters: with what completed() tells of them; items: the tiles, to say how many follow
  props: { filters: Array, chosen: Object, items: Array, today: Number },
  emits: ['choose', 'clear'],

  setup(props, { emit, expose }) {
    expose({})
    const open = ref('') // the id of the filter whose window is open
    const news = ref('') // what a screen reader is told of the last change
    const opened = computed(() => props.filters.find((filter) => filter.id === open.value) || null)
    const isChanged = computed(() => props.filters.some((filter) => !same(props.chosen[filter.id], startOf(filter))))
    const sayOf = (filter) => wordsFor(filter, props.chosen[filter.id])
    const isMoved = (filter) => filter.kind === 'date' && canMove(props.chosen[filter.id])
    const move = (filter, by) => emit('choose', { id: filter.id, value: movedBy(props.chosen[filter.id], by, props.today) })
    const counted = computed(() => props.items.filter((tile) => tile.type !== 'words'))
    const following = (filter) => counted.value.filter((tile) => tile.follows?.some((line) => line.filter === filter.id)).length
    watch(
      () => props.chosen,
      (now, was) => {
        const changed = props.filters.filter((filter) => was[filter.id] !== undefined && !same(now[filter.id], was[filter.id]))
        if (changed.length) {
          news.value = changed.map((filter) => `${filter.name}: ${sayOf(filter)}. ${t('{0} of {1} tiles follow.', following(filter), counted.value.length)}`).join(' ')
        }
      },
    )
    // A window that is closed chooses nothing any more: what it held can still say so as it goes.
    const choose = (value) => {
      if (open.value) {
        emit('choose', { id: open.value, value })
      }
    }
    const row = ref(null)
    // Its button goes as it is pressed: the keys go on at the first filter.
    const clear = () => {
      row.value.querySelector('.ds-choose').focus()
      emit('clear')
    }
    return { open, opened, news, isChanged, sayOf, isMoved, move, choose, row, clear, t }
  },
}
</script>

<template>
  <div ref="row" class="ds-filters" role="group" :aria-label="t('What is shown')">
    <div v-for="filter in filters" :key="filter.id" class="ds-filter">
      <button v-if="isMoved(filter)" type="button" class="ds-step" :aria-label="t('The time before')" :title="t('The time before')" @click="move(filter, -1)"><span aria-hidden="true">‹</span></button>
      <button type="button" class="ds-choose" :class="{on: chosen[filter.id].length}" aria-haspopup="dialog" @click="open = filter.id"><span>{{ filter.name }}:</span> <b>{{ sayOf(filter) }}</b><i aria-hidden="true" /></button>
      <button v-if="isMoved(filter)" type="button" class="ds-step" :aria-label="t('The time after')" :title="t('The time after')" @click="move(filter, 1)"><span aria-hidden="true">›</span></button>
    </div>
    <button v-if="isChanged" type="button" class="ds-clear" @click="clear">{{ t('Take all off') }}</button>
    <p class="sr" aria-live="polite">{{ news }}</p>
    <FilterWindow v-if="opened" :key="open" :filter="opened" :value="chosen[open]" @choose="choose" @close="open = ''" />
  </div>
</template>
