<script>
// The panel for a piece: what its kind asks for (blocks.js), and how it stands on a phone.
import { computed } from 'vue'
import { PanelPart, PanelPick, StudioIcon, t, useSide } from 'studio-kit'

import PieceField from './PieceField.vue'
import { PIECES } from './blocks.js'
import { SEEN_ON } from './choices.js'

export default {
  name: 'EditPiece',
  components: { PanelPart, PanelPick, PieceField, StudioIcon },
  props: { item: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const kind = computed(() => PIECES[props.item.type])
    const isOrdered = computed(() => site.pickedSection().items.some((item) => item.phone))
    const seenOn = (where) => site.setItem({ hide_on: where })
    return { site, kind, isOrdered, seenOn, SEEN_ON, t }
  },
}
</script>

<template>
  <header class="st-head"><StudioIcon :name="kind.icon" :size="20" /><b>{{ kind.label }}</b></header>
  <p v-if="Array.isArray(item.text)" class="st-hint">{{ t('Double-click the words on the page to type in them.') }}</p>
  <PieceField v-for="field in kind.fields" :key="field.key" :field="field" :of="item" @set="({more, key}) => site.setItem(more, key)" />
  <PanelPart :title="t('On a phone')" :folded="!item.hide_on && !isOrdered">
    <PanelPick listed :label="t('Seen')" :choices="SEEN_ON" :model-value="item.hide_on || ''" @update:model-value="seenOn" />
    <p class="st-hint">{{ t('On a phone the pieces stand below each other.') }}</p>
    <div class="ws-buttons"><button type="button" class="st-button" @click="site.moveOnPhone(-1)"><StudioIcon name="up" />{{ t('Earlier') }}</button><button type="button" class="st-button" @click="site.moveOnPhone(1)"><StudioIcon name="down" />{{ t('Later') }}</button>
      <button v-if="isOrdered" type="button" class="st-button" @click="site.forgetPhoneOrder()">{{ t('As on the computer') }}</button></div>
  </PanelPart>
</template>
