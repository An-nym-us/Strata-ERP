<script>
// How high a section is, where its content stands in it where it is higher than that, and how wide it is. Part of its panel
// (EditSection.vue).
import { PanelPick, t, useSide } from 'studio-kit'

import { unlessUsual } from './ground.js'

const HEIGHTS = [['', t('As its content')], ['half', t('Half the screen')], ['most', t('Most of it')], ['whole', t('The whole screen')]]
const STANDS = [['middle', t('In the middle')], ['top', t('At the top')], ['bottom', t('At the bottom')]]
const WIDTHS = [['page', t('As the page')], ['narrow', t('Narrow to read')], ['wide', t('Wide')], ['edge', t('From edge to edge')]]

export default {
  name: 'SectionPlace',
  components: { PanelPick },
  props: { section: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const set = (more) => site.setSection(props.section.id, more)
    // Without a height there is no place to stand at.
    const setHeight = (height) => set(height ? { height } : { height: undefined, stands: undefined })
    const setStand = (place) => set({ stands: unlessUsual(place, 'middle') })
    const setWidth = (width) => set({ width: unlessUsual(width, 'page') })
    return { setHeight, setStand, setWidth, HEIGHTS, STANDS, WIDTHS, t }
  },
}
</script>

<template>
  <PanelPick listed :label="t('Height')" :choices="HEIGHTS" :hint="section.height ? t('The screen of whoever visits the page counts. With more in it the section gets higher.') : ''" :model-value="section.height || ''" @update:model-value="setHeight" />
  <PanelPick v-if="section.height" listed :label="t('Its content stands')" :choices="STANDS" :model-value="section.stands || 'middle'" @update:model-value="setStand" />
  <PanelPick listed :label="t('Width')" :choices="WIDTHS" :model-value="section.width || 'page'" @update:model-value="setWidth" />
</template>
