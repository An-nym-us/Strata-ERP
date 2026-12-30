<script>
// The box behind a piece: its colour, a line around it, its corners, a shadow, and the room inside. Part of the panel of a piece
// (EditPiece.vue). The colour its section has already is not offered: it would not be seen.
import { computed } from 'vue'
import { PanelPick, t, useSide } from 'studio-kit'

import { BOX_LOOKS, GROUNDS, coloursOn, isBoxSeen, withBox } from './ground.js'

const ROOMS = [['', t('As usual')], ['none', t('None')], ['small', t('Little')], ['large', t('Much')]]

export default {
  name: 'BoxChoice',
  components: { PanelPick },
  props: { item: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const grounds = computed(() => [['', t('Nothing')], ...coloursOn(site.pickedSection().background, props.item.box, GROUNDS)])
    const set = (key, value) => site.setItem(withBox(props.item, { [key]: value }))
    const hasRoom = computed(() => isBoxSeen(props.item))
    return { grounds, set, hasRoom, BOX_LOOKS, ROOMS, t }
  },
}
</script>

<template>
  <PanelPick listed :label="t('Behind it')" :choices="grounds" :model-value="item.box || ''" @update:model-value="set('box', $event)" />
  <PanelPick v-for="look in BOX_LOOKS" :key="look.key" :listed="look.listed" :label="look.label" :choices="look.choices" :model-value="item[look.key] || ''" @update:model-value="set(look.key, $event)" />
  <PanelPick v-if="hasRoom" :label="t('Room inside')" :choices="ROOMS" :model-value="item.box_room || ''" @update:model-value="set('box_room', $event)" />
</template>
