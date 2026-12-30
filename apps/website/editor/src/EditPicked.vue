<script>
// The panel for what is picked on the page: the header, the footer, a section or a piece.
import { computed } from 'vue'
import { StudioIcon, t, useSide } from 'studio-kit'

import EditFooter from './EditFooter.vue'
import EditHeader from './EditHeader.vue'
import EditPiece from './EditPiece.vue'
import EditSection from './EditSection.vue'

export default {
  name: 'EditPicked',
  components: { EditFooter, EditHeader, EditPiece, EditSection, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const section = computed(() => site.pickedSection())
    const item = computed(() => site.pickedItem())
    const part = computed(() => (site.picked && site.picked.part) || '')
    const beside = computed(() => (section.value ? site.sectionsBeside(section.value.id) : []))
    return { site, section, item, part, beside, t }
  },
}
</script>

<template>
  <EditFooter v-if="part === 'footer'" />
  <EditHeader v-else-if="part" />
  <div v-else-if="!section" class="st-empty"><StudioIcon name="section" :size="34" /><b>{{ t('Nothing picked yet') }}</b><p>{{ t('Click something on the page to change it. Double-click words to type in them.') }}</p></div>
  <EditPiece v-else-if="item" :key="item.id" :item="item" />
  <EditSection v-else :key="section.id" :section="section" />
  <footer v-if="section" class="st-acts">
    <template v-if="!item"><button type="button" class="st-button" :disabled="beside[0] === section" @click="site.moveSection(-1)"><StudioIcon name="up" />{{ t('Up') }}</button>
      <button type="button" class="st-button" :disabled="beside[beside.length - 1] === section" @click="site.moveSection(1)"><StudioIcon name="down" />{{ t('Down') }}</button></template>
    <button v-else type="button" class="st-button" @click="site.pick(section.id)"><StudioIcon name="section" />{{ t('Its section') }}</button>
    <button type="button" class="st-button" @click="site.copyPicked()"><StudioIcon name="copy" />{{ t('Copy') }}</button>
    <button type="button" class="st-button" @click="site.removePicked()"><StudioIcon name="trash" />{{ t('Remove') }}</button>
  </footer>
</template>
