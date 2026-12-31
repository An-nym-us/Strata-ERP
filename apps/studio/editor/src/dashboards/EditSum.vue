<script>
// The part of the panel for a number that is worked out of others, as a sentence: take this, and do that with this other one.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPick from '../kit/PanelPick.vue'
import PanelText from '../kit/PanelText.vue'
import { useSide } from '../kit/own-side.js'
import { calledSo } from './choices.js'
import { WAYS, partsFor, wordsOfSum } from './sums.js'
import { useTypedNumber } from './typed.js'

export default {
  name: 'EditSum',
  components: { PanelPick, PanelText },
  props: { tile: Object },

  setup(props, { expose }) {
    expose({})
    const board = useSide()
    const numbers = computed(() => partsFor(board.items, props.tile).map((one) => [one.id, calledSo(one)]))
    const others = computed(() => [...numbers.value, ['', t('A number I type')]])
    const isShare = (how) => how === 'divided' || how === 'percent' // for which there has to be something to divide by
    const typed = useTypedNumber({
      about: () => `${props.tile.id} ${props.tile.second || ''} ${props.tile.how}`, // what is wrong for one way may be right for another
      kept: () => props.tile.number || '',
      keep: (number) => board.say({ number }, 'number'),
      isFine: (number) => number !== null && (number > 0 || (number === 0 && !isShare(props.tile.how))),
    })
    // Nothing is divided by 0: where one was typed it is 1 then.
    const setHow = (how) => board.say({ how, ...(isShare(how) && !props.tile.second && !Number(props.tile.number) ? { number: '1' } : {}) })
    const setSecond = (second) => board.say({ second, number: second ? '' : '1' })
    const words = computed(() => wordsOfSum(props.tile, board.items))
    const wrong = computed(() => (typed.isWrong.value ? (isShare(props.tile.how) ? t('A number above 0, with at most 12 digits and 2 decimals.') : t('A number with at most 12 digits and 2 decimals.')) : ''))
    return { board, numbers, others, typed: typed.words, type: typed.type, end: typed.end, setHow, setSecond, words, wrong, WAYS, t }
  },
}
</script>

<template>
  <PanelPick :label="t('Take')" listed :model-value="tile.first" :choices="numbers" @update:model-value="board.say({first: $event})" />
  <PanelPick :label="t('and')" listed :model-value="tile.how" :choices="WAYS" @update:model-value="setHow" />
  <PanelPick :label="t('this')" listed :model-value="tile.second || ''" :choices="others" @update:model-value="setSecond" />
  <PanelText v-if="!tile.second" :label="t('The number')" :most="20" :model-value="typed" :hint="wrong" @update:model-value="type" @typed="end" />
  <p class="st-hint">{{ words }}</p>
</template>
