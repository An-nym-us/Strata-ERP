<script>
// Beside one label: how large it is shown, and the whole sheet small, with the place of one label filled in.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import { labelInWords } from './paperlooks.js'

const MOST_TIMES = 3

export default {
  name: 'LabelTools',
  props: { sheet: Object, times: Number, known: Boolean }, // sheet: how it is divided (labelSheet); known: whether its size is, or it is drawn as A4
  emits: ['zoom'],

  setup(props, { expose }) {
    expose({})
    const places = computed(() => {
      const { across, down, edges: [top, beside], wide, high } = props.sheet
      return Array.from({ length: across * down }, (_, nth) => ({ x: beside + ((nth % across) * wide), y: top + (Math.floor(nth / across) * high) }))
    })
    return { places, labelInWords, MOST_TIMES, t }
  },
}
</script>

<template>
  <aside class="st-label-tools">
    <div class="st-choices" role="group" :aria-label="t('How large it is shown')">
      <button type="button" :disabled="times <= 1" :aria-label="t('Smaller')" :title="t('Smaller')" @click="$emit('zoom', times - 1)">-</button>
      <output>{{ t('{0}x', times) }}</output>
      <button type="button" :disabled="times >= MOST_TIMES" :aria-label="t('Larger')" :title="t('Larger')" @click="$emit('zoom', times + 1)">+</button>
    </div>
    <svg class="st-label-sheet" :viewBox="`0 0 ${sheet.sides[0]} ${sheet.sides[1]}`" aria-hidden="true">
      <rect :width="sheet.sides[0]" :height="sheet.sides[1]" class="paper" />
      <rect v-for="(place, nth) in places" :key="nth" :x="place.x" :y="place.y" :width="sheet.wide" :height="sheet.high" :class="{on: !nth}" />
    </svg>
    <p class="st-hint">{{ t('{0} beside, {1} below', sheet.across, sheet.down) }}<br>{{ labelInWords(sheet) }}</p>
    <p v-if="!known" class="st-hint">{{ t('The paper is the usual one of your country. It is drawn as A4 here.') }}</p>
    <p class="st-hint">{{ t('On your screen this can differ a little. On paper it is exact.') }}</p>
  </aside>
</template>
