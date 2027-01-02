<script>
// The panel for how a part of a printed document looks that is no words: the width of a column and what is added up under it, how large a
// QR code is, a group as facts or as sums, the colour of a line.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPick from '../kit/PanelPick.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import PanelText from '../kit/PanelText.vue'
import PaperColors from './PaperColors.vue'
import { remade } from './changes.js'
import { isAmount } from './paper.js'
import { shareChoices, sideChoices, sideOf, squareChoices } from './paperlooks.js'
import { usePaperPart } from './paperpart.js'
import { codeOf } from './places.js'

const MOST_WORDS = 80 // letters before a sum

export default {
  name: 'PaperLooks',
  components: { PanelPick, PanelSwitch, PanelText, PaperColors },

  setup(_props, { expose }) {
    expose({})
    const { node, tag, isColumn, isLabels, field, change, withSet, set } = usePaperPart()
    const isSquare = computed(() => !isColumn.value && codeOf(node.value) === 'qrcode')
    const canBeSummed = computed(() => isColumn.value && Boolean(field.value) && isAmount(field.value))
    const setSum = (words) => words.trim() && set('sum', words)
    // A group made here is made as the other kind; of an app's own it is said that it is one.
    const setTotals = (kind) => change((changes, picked) => (picked.added ? remade(changes, picked, { kind: kind || 'facts' }) : withSet(changes, picked, 'class', kind)))
    const GROUPS = [['', t('Side by side'), 'pairs'], ['totals', t('Sums at the right'), 'number']]
    return { node, tag, isColumn, isLabels, isSquare, canBeSummed, set, setSum, setTotals, GROUPS, sides: sideChoices(), sideOf, MOST_WORDS, shareChoices, squareChoices, t }
  },
}
</script>

<template>
  <PanelPick v-if="isSquare" :label="t('How large it is')" :model-value="node.attrs.width || ''" :choices="squareChoices(node.attrs.width)" listed @update:model-value="set('width', $event)" />
  <PanelPick v-if="tag === 'group' && !isLabels" :label="t('How they stand')" :model-value="node.attrs.class === 'totals' ? 'totals' : ''" :choices="GROUPS" @update:model-value="setTotals" />
  <PaperColors v-else-if="tag === 'hr' && !isLabels" :label="t('Colour')" :model-value="node.attrs.color || ''" @update:model-value="set('color', $event)" />
  <template v-else-if="isColumn">
    <PanelPick :label="t('How wide it is')" :model-value="node.attrs.width || ''" :choices="shareChoices(node.attrs.width)" listed @update:model-value="set('width', $event)" />
    <template v-if="canBeSummed">
      <PanelSwitch :label="t('Add it up below the table')" :model-value="Boolean(node.attrs.sum)" @update:model-value="set('sum', $event ? t('Total') : '')" />
      <PanelText v-if="node.attrs.sum" :label="t('The words for that')" :model-value="node.attrs.sum" :most="MOST_WORDS" @update:model-value="setSum" />
    </template>
    <PanelSwitch :label="t('Only if something stands in it')" :model-value="node.attrs.hide_empty === '1'" :hint="t('When no line has anything in this column, the whole column is left out and the others get its room. A 0 counts as nothing.')" @update:model-value="set('hide_empty', $event ? '1' : '')" />
  </template>
  <PanelPick v-else-if="isSquare && !isLabels" :label="t('Where it stands')" :model-value="sideOf(node)" :choices="sides" @update:model-value="set('align', $event)" />
</template>
