<script>
// The panel for a whole printed document: the paper it is printed on, and who may print it.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import SheetOfLabels from './SheetOfLabels.vue'
import { isOffMenu } from './paperchanges.js'
import { marginChoices, paperChoices } from './paperlooks.js'
import { usePaperPart } from './paperpart.js'

export default {
  name: 'PaperSheet',
  components: { PanelPart, PanelPick, PanelSwitch, SheetOfLabels },

  setup(_props, { expose }) {
    expose({})
    const { screen, documents, node, isLabels, set, isOpen } = usePaperPart()
    const isOwn = computed(() => Boolean(documents.current?.own))
    const isInMenu = computed(() => !isOffMenu(screen.homes))
    const WAYS = [['', t('As the company has it')], ['portrait', t('Upright')], ['landscape', t('Across')]]
    return { documents, node, set, isOpen, isOwn, isInMenu, isLabels, WAYS, paperChoices, marginChoices, t }
  },
}
</script>

<template>
  <SheetOfLabels v-if="isLabels && isOpen('look')" />
  <PanelPart v-else-if="isOpen('look')" :title="t('Paper')">
    <PanelPick :label="t('Size')" :model-value="node.attrs.paper || ''" :choices="paperChoices(node.attrs.paper)" listed @update:model-value="set('paper', $event)" />
    <PanelPick :label="t('Which way it lies')" :model-value="node.attrs.orientation || ''" :choices="WAYS" listed @update:model-value="set('orientation', $event)" />
    <PanelPick :label="t('How much stays free round it')" :model-value="node.attrs.margins || ''" :choices="marginChoices(node.attrs.margins)" listed @update:model-value="set('margins', $event)" />
    <PanelSwitch :label="t('With the head and the foot of the company')" :model-value="node.attrs.bare !== '1'" @update:model-value="set('bare', $event ? '' : '1')" />
  </PanelPart>
  <PanelPart :title="t('Who may print it')">
    <p class="st-hint">{{ t('Everybody who may see the records. Nobody gets more on paper than they may see.') }}</p>
    <PanelSwitch v-if="isOwn" :label="t('In the Print menu')" :model-value="isInMenu" :hint="t('Switched off, nobody finds it there. Whoever may see the records can still get it from a button that prints it.')" @update:model-value="set('menu', $event ? '' : '0')" />
    <p v-else-if="documents.isOfWindow" class="st-hint">{{ t('A window of the app prints this. It stands in no Print menu.') }}</p>
    <p v-else class="st-hint">{{ t('This document comes with an app, so it always stands in the Print menu.') }}</p>
  </PanelPart>
</template>
