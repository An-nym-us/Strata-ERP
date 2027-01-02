<script>
// Whether a new document is a letter or a sheet of labels, and which sheet: one of a few that are usual, or with numbers of one's own.
import { computed, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import PanelNumber from '../kit/PanelNumber.vue'
import PanelPick from '../kit/PanelPick.vue'
import { useSide } from '../kit/own-side.js'
import { calledSheet, labelInWords } from './paperlooks.js'
import { LABEL, labelSheet, usualPaper } from './sheet.js'

const SHEETS = { '2x7': { across: 2, down: 7 }, '4x7': { across: 4, down: 7 }, '4x12': { across: 4, down: 12 }, roll: { across: 1, down: 1, paper: [57, 32] } }

export default {
  name: 'NewSheet',
  components: { PanelNumber, PanelPick },
  props: { modelValue: Object }, // { across, down, paper: of a roll its two sides }, null for a letter
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const side = useSide()
    const usual = ref(usualPaper({})) // of the company, once it is known
    attempt(async () => {
      usual.value = await side.documents.paperNow()
    })
    const sheetOf = ({ across, down, paper }) => labelSheet({ labels: `${across}x${down}`, paper: paper ? paper.join('x') : '' }, usual.value.sides)
    const which = ref('4x7')
    const choose = (key) => {
      which.value = key
      emit('update:modelValue', SHEETS[key] || props.modelValue)
    }
    const calledRoll = ([wide, high]) => t('A roll of labels, {0} x {1} mm', wide, high)
    const choices = computed(() => [
      ...Object.entries(SHEETS).map(([key, one]) => [key, one.paper ? calledRoll(one.paper) : t('{0}, one label {1}', calledSheet(key), labelInWords(sheetOf(one)))]),
      ['own', t('More...')],
    ])
    const setKind = (kind) => (kind === 'labels' ? choose('4x7') : emit('update:modelValue', null))
    const set = (values) => emit('update:modelValue', { ...props.modelValue, ...values })
    const now = computed(() => sheetOf(props.modelValue))
    const size = computed(() => labelInWords(now.value))
    // On a roll each label keeps room for a line.
    const limits = computed(() => {
      const { across, down } = props.modelValue
      const [wide, high] = props.modelValue.paper || [Infinity, Infinity]
      return { across: Math.min(LABEL.mostAcross, Math.floor(wide / LABEL.leastWide)), down: Math.min(LABEL.mostDown, Math.floor(high / LABEL.leastHigh)), wide: across * LABEL.leastWide, high: down * LABEL.leastHigh }
    })
    const PAPERS = [['', t('The paper of the company')], ['roll', t('A roll of labels')]]
    const setPaper = (kind) => set(kind === 'roll' ? SHEETS.roll : { paper: undefined })
    const KINDS = [['letter', t('A letter')], ['labels', t('Labels')]]
    return { usual, which, choose, choices, setKind, set, size, limits, PAPERS, setPaper, KINDS, LABEL, t }
  },
}
</script>

<template>
  <PanelPick :label="t('What is it?')" :model-value="modelValue ? 'labels' : 'letter'" :choices="KINDS" @update:model-value="setKind" />
  <template v-if="modelValue">
    <PanelPick :label="t('Which sheet?')" :model-value="which" :choices="choices" listed @update:model-value="choose" />
    <template v-if="which === 'own'">
      <PanelPick :label="t('Paper')" :model-value="modelValue.paper ? 'roll' : ''" :choices="PAPERS" @update:model-value="setPaper" />
      <template v-if="modelValue.paper">
        <PanelNumber :label="t('Width in millimetres')" :model-value="modelValue.paper[0]" :least="limits.wide" :most="LABEL.mostRoll" @update:model-value="set({paper: [$event, modelValue.paper[1]]})" />
        <PanelNumber :label="t('Height in millimetres')" :model-value="modelValue.paper[1]" :least="limits.high" :most="LABEL.mostRoll" @update:model-value="set({paper: [modelValue.paper[0], $event]})" />
      </template>
      <PanelNumber :label="t('beside each other')" :model-value="modelValue.across" :least="1" :most="limits.across" @update:model-value="set({across: $event})" />
      <PanelNumber :label="t('below each other')" :model-value="modelValue.down" :least="1" :most="limits.down" @update:model-value="set({down: $event})" />
      <p class="st-hint">{{ t('One label: {0}', size) }}</p>
    </template>
    <p v-if="!usual.isKnown && !modelValue.paper" class="st-hint">{{ t('The paper is the usual one of your country. The sizes here are those on A4.') }}</p>
  </template>
</template>
