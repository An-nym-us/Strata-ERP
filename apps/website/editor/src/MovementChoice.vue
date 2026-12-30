<script>
// How a section, or with `inTurn` given one of its pieces, comes into view when a visitor first sees it: the way, how
// strongly and when it begins; and a button that shows it once more, for the page itself stands still here. `inTurn`: whether
// the section of the piece brings its pieces one after the other.
import { computed } from 'vue'
import { PanelPick, PanelSwitch, StudioIcon, t, useSide } from 'studio-kit'

import { STRENGTHS } from './choices.js'

export default {
  name: 'MovementChoice',
  components: { PanelPick, PanelSwitch, StudioIcon },
  props: { of: Object, isPiece: Boolean, inTurn: Boolean },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const set = (more) => site.setMovement(more)
    const setStrength = (strength) => set({ appear_by: strength })
    const setBeginning = (tenths) => set({ appear_after: Number(tenths) })
    const setInTurn = (isOn) => set({ in_turn: isOn })
    const showAgain = () => site.showMovement()
    const ways = computed(() => [['', props.inTurn ? t('As its section says') : t('Stands still')], ['rise', t('Rises')], ['drop', t('Comes down')], ['side', t('From the side')], ['far', t('From the other side')], ['grow', t('Grows')], ['fade', t('Fades in')]])
    const wordsFor = (tenths) => {
      if (tenths === 0) {
        return t('At once')
      }
      return tenths === 10 ? t('A second later') : t('{0} seconds later', (tenths / 10).toLocaleString())
    }
    const begins = computed(() => [...new Set([0, 3, 6, 10, 20, props.of.appear_after || 0])].sort((one, other) => one - other).map((tenths) => [tenths, wordsFor(tenths)]))
    const moves = computed(() => Boolean(props.of.appear || props.inTurn))
    const isStill = matchMedia('(prefers-reduced-motion: reduce)').matches
    return { set, setStrength, setBeginning, setInTurn, showAgain, ways, begins, moves, isStill, STRENGTHS, t }
  },
}
</script>

<template>
  <PanelPick listed :label="t('When it comes into view')" :choices="ways" :model-value="of.appear || ''" @update:model-value="set({appear: $event})" />
  <template v-if="of.appear">
    <PanelPick v-if="of.appear !== 'fade'" :label="t('How strongly')" :choices="STRENGTHS" :model-value="of.appear_by || 'usual'" @update:model-value="setStrength" />
    <PanelPick v-if="isPiece" listed :label="t('Begins')" :choices="begins" :model-value="of.appear_after || 0" @update:model-value="setBeginning" />
    <PanelSwitch v-else :label="t('One piece after the other')" :model-value="Boolean(of.in_turn)" @update:model-value="setInTurn" />
  </template>
  <p v-if="moves && isStill" class="st-hint">{{ t('Your computer is set to show no movement, so you see none here. Visitors who want none see none either.') }}</p>
  <button v-else-if="moves" type="button" class="st-button" @click="showAgain"><StudioIcon name="redo" />{{ t('Show it again') }}</button>
</template>
