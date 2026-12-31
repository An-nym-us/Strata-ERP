<script>
// A number, which counts up to what it is, and what it is held against: the same number of another time, and a goal.
import { computed } from 'vue'

import { changeOf, showChange } from '@client/charts/compared.js'
import { digitsOfMeasure, showMeasure } from '@client/charts/measures.js'
import { formatNumber } from '@client/server/moments.js'
import CountUp from '@client/shared/CountUp.vue'
import { t } from '@client/shared/texts.js'
import { timeName } from './periods.js'

const FROM_LEFT = '\u200e' // unseen: keeps a sign before its number where people read from the right
const EXACT = 12 // digits a share is worked out to: 100 * 0.29 is a little less than 29 for a computer

export default {
  name: 'NumberTile',
  components: { CountUp },
  // narrowed: a reader looks at a part of it, for which its goal was not made
  props: { tile: Object, said: Object, canOpen: Boolean, narrowed: Boolean },
  emits: ['open'],

  setup(props, { expose }) {
    expose({})
    // An average of whole numbers is seldom one.
    const isBetween = computed(() => props.tile.how === 'avg' && props.said.measure.field?.type === 'integer')
    const digits = computed(() => (isBetween.value ? 1 : digitsOfMeasure(props.said.measure)))
    const show = (value) => (isBetween.value ? formatNumber(value, 1) : showMeasure(props.said.measure, value))
    const under = computed(() => [props.tile.title ? '' : props.said.measure.label, props.said.time ? timeName(props.said.time) : ''].filter(Boolean).join(', '))

    // { arrow, words, spoken, both, isWorse }; null where nothing is compared, as while a time that is running has no number so far and the
    // one before it has.
    const change = computed(() => {
      const { value, compared } = props.said
      if (!compared || value === null || (compared.now === null && compared.was !== null)) {
        return null
      }
      const { was, now, words } = compared
      const exactly = changeOf(now, was)
      if (exactly === null) {
        const nothing = t('Nothing {0} to compare with', words)
        return { arrow: '', words: nothing, spoken: nothing, both: null, isWorse: false }
      }
      const by = Number(exactly.toFixed(1)) // as it is read: what reads as 0.0% went neither up nor down
      const size = `${formatNumber(Math.abs(by), 1)}%`
      return {
        arrow: by > 0 ? '↑' : by < 0 ? '↓' : '→',
        words: t('{0} against {1}', FROM_LEFT + showChange(by), words),
        spoken: by > 0 ? t('{0} more than {1}', size, words) : by < 0 ? t('{0} less than {1}', size, words) : t('As much as {0}', words),
        both: t('{0} then, {1} now', show(was), show(now)),
        isWorse: props.tile.less ? by > 0 : by < 0,
      }
    })
    // { words, share: how much of the bar is full, null for none }; null where there is no goal. Rounded away from it: 99.9% is not there yet,
    // and 100.1% is too much already where less is better.
    const goal = computed(() => {
      const { value } = props.said
      if (!props.tile.goal || props.narrowed || value === null) {
        return null
      }
      const round = props.tile.less ? Math.ceil : Math.floor
      const percent = round(Number(((100 * value) / Number(props.tile.goal)).toPrecision(EXACT)))
      const words = [formatNumber(percent), formatNumber(props.tile.goal, (props.tile.goal.split('.')[1] || '').length)]
      return props.tile.less ? { words: t('{0}% of at most {1}', ...words), share: null } : { words: t('{0}% of {1}', ...words), share: Math.min(Math.max(percent, 0), 100) }
    })
    const lines = computed(() => [change.value, goal.value].filter(Boolean).length)
    return { show, digits, under, change, goal, lines, t }
  },
}
</script>

<template>
  <component :is="canOpen ? 'button' : 'div'" :type="canOpen ? 'button' : null" class="ds-number" :class="[`with-${lines}`]" :title="canOpen ? t('Show the records') : null" @click="$emit('open')">
    <b><span v-if="said.value === null">–</span><CountUp v-else :value="said.value" :digits="digits" :show="show" arrive /></b>
    <span v-if="under" class="ds-when">{{ under }}</span>
    <span v-if="change" class="ds-change" :class="{'change-less': change.isWorse}" :title="change.both"><span aria-hidden="true"><i v-if="change.arrow">{{ change.arrow }}</i> {{ change.words }}</span><span class="sr">{{ change.spoken }}</span></span>
    <span v-if="goal" class="ds-goal"><i v-if="goal.share !== null" aria-hidden="true"><i :style="{inlineSize: `${goal.share}%`}" /></i>{{ goal.words }}</span>
  </component>
</template>
