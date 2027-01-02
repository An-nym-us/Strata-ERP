<script>
// The panel for a whole sheet of labels: how many stand on it, on which paper, and how many of each are printed.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelNumber from '../kit/PanelNumber.vue'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import { labelInWords } from './paperlooks.js'
import { usePaperPart } from './paperpart.js'
import { LABEL, labelSheet, pairIn, usualPaper } from './sheet.js'

const ROLL = { paper: '57x32', labels: '1x1' } // what one begins with: a size many printers of labels take
const SHEET = { paper: '', labels: '4x7' }

export default {
  name: 'SheetOfLabels',
  components: { PanelNumber, PanelPart, PanelPick },

  setup(_props, { expose }) {
    expose({})
    const { screen, node, change, withSet, set } = usePaperPart()
    const sheet = computed(() => labelSheet(node.value.attrs, usualPaper(screen.papers.shown).sides))
    // What is typed leaves each label room for a line: on the way to a larger number nothing is refused.
    const limits = computed(() => {
      const { isRoll, across, down, sides: [wide, high] } = sheet.value
      const { mostAcross, mostDown, leastWide, leastHigh } = LABEL
      return { across: isRoll ? Math.min(mostAcross, Math.floor(wide / leastWide)) : mostAcross, down: isRoll ? Math.min(mostDown, Math.floor(high / leastHigh)) : mostDown, wide: leastWide * across, high: leastHigh * down }
    })
    const setLabels = (across, down) => set('labels', `${across}x${down}`)
    const setPaper = (wide, high) => set('paper', `${wide}x${high}`)
    // On a roll one label comes after the other; a sheet of the company's has as many as the app says, where that is one.
    const setRoll = (kind) => {
      const { labels = '', paper } = screen.shipped.attrs
      const wanted = kind === 'roll' ? ROLL : { ...SHEET, ...(pairIn(labels) && !paper ? { labels } : {}) }
      change((changes, picked) => Object.entries(wanted).reduce((list, [attribute, value]) => withSet(list, picked, attribute, value), changes))
    }
    const counts = computed(() => {
      const numbers = Object.values(screen.fields).filter((field) => field.type === 'integer' && field.name !== 'id').map((field) => [field.name, field.label])
      const { copies } = node.value.attrs
      return [['', t('One')], ...numbers, ...(copies && !numbers.some(([name]) => name === copies) ? [[copies, copies]] : [])]
    })
    const PAPERS = [['', t('The paper of the company')], ['roll', t('A roll of labels')]]
    return { node, sheet, limits, setLabels, setPaper, setRoll, counts, set, PAPERS, LABEL, labelInWords, t }
  },
}
</script>

<template>
  <PanelPart :title="t('On one sheet')">
    <PanelNumber :label="t('beside each other')" :model-value="sheet.across" :least="1" :most="limits.across" @update:model-value="setLabels($event, sheet.down)" />
    <PanelNumber :label="t('below each other')" :model-value="sheet.down" :least="1" :most="limits.down" @update:model-value="setLabels(sheet.across, $event)" />
    <PanelPick :label="t('Paper')" :model-value="sheet.isRoll ? 'roll' : ''" :choices="PAPERS" listed @update:model-value="setRoll" />
    <template v-if="sheet.isRoll">
      <PanelNumber :label="t('Width in millimetres')" :model-value="sheet.sides[0]" :least="limits.wide" :most="LABEL.mostRoll" @update:model-value="setPaper($event, sheet.sides[1])" />
      <PanelNumber :label="t('Height in millimetres')" :model-value="sheet.sides[1]" :least="limits.high" :most="LABEL.mostRoll" @update:model-value="setPaper(sheet.sides[0], $event)" />
      <p class="st-hint">{{ t('One label is at least {0} by {1} millimetres.', LABEL.leastWide, LABEL.leastHigh) }}</p>
    </template>
    <p class="st-hint">{{ t('One label: {0}', labelInWords(sheet)) }}</p>
    <PanelPick :label="t('How many of each')" :model-value="node.attrs.copies || ''" :choices="counts" listed @update:model-value="set('copies', $event)" />
    <p v-if="!sheet.isRoll" class="st-hint">{{ t('Measure your sheet with a ruler first. The outer edge is {0} mm above and below and {1} mm at the sides, and there is no gap between the labels. A sheet with gaps cannot be described yet.', LABEL.sheetTop, LABEL.sheetSide) }}</p>
  </PanelPart>
</template>
