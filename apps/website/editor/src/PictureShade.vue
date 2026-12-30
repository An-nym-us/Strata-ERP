<script>
// How words are read on the picture behind a section: their colour, how much shade is between them and the picture, and what of the
// picture stays in sight. Part of the panel of a section (EditSection.vue).
import { computed } from 'vue'
import { PanelPick, t, useSide } from 'studio-kit'

import { unlessUsual } from './ground.js'

const INKS = [['light', t('Light')], ['dark', t('Dark')]]
const SHADES = [['usual', t('Usual')], ['none', t('None')], ['little', t('Little')], ['much', t('Much')], ['full', t('Even all over')]]
const PLACES = [['', t('As usual')], ['middle', t('The middle')], ['top', t('The top')], ['bottom', t('The bottom')], ['left', t('The left')], ['right', t('The right')]]

export default {
  name: 'PictureShade',
  components: { PanelPick },
  props: { section: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const set = (more) => site.setSection(props.section.id, more)
    const setInk = (ink) => set({ ink })
    const setShade = (shade) => set({ shade: unlessUsual(shade, 'usual') })
    const setPlace = (focus) => set({ focus: unlessUsual(focus) })
    const hint = computed(() => (['none', 'little'].includes(props.section.shade) ? t('On a restless picture words are hard to read. Choose more shade then.') : ''))
    return { setInk, setShade, setPlace, hint, INKS, SHADES, PLACES, t }
  },
}
</script>

<template>
  <PanelPick :label="t('Words on the picture')" :choices="INKS" :model-value="section.ink || 'light'" @update:model-value="setInk" />
  <PanelPick listed :label="t('Shade on the picture')" :choices="SHADES" :hint="hint" :model-value="section.shade || 'usual'" @update:model-value="setShade" />
  <PanelPick listed :label="t('What stays in sight')" :choices="PLACES" :model-value="section.focus || ''" @update:model-value="setPlace" />
</template>
