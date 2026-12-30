<script>
// The panel for what stands under every page: sections as on a page, and a last line.
import { PanelText, StudioIcon, t, useSide } from 'studio-kit'

import SectionTile from './SectionTile.vue'
import { READY_GROUPS } from './ready.js'

export default {
  name: 'EditFooter',
  components: { PanelText, SectionTile, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    return { site, footers: READY_GROUPS.find((group) => group.key === 'footers').sections, t }
  },
}
</script>

<template>
  <header class="st-head"><StudioIcon name="section" :size="20" /><b>{{ t('Footer') }}</b><span class="st-kind">{{ t('on every page') }}</span></header>
  <p class="st-hint">{{ t('It is made of sections, like a page. Click one of them to change it.') }}</p>
  <PanelText data-field="copyright" :label="t('Last line')" :placeholder="t('© Your name')" :model-value="site.draft.shared.content.copyright" @update:model-value="site.setShared({copyright: $event}, 'copyright')" />
  <h4 class="st-label">{{ t('Ready sections') }}</h4>
  <SectionTile v-for="ready in footers" :key="ready.label" :ready="ready" />
</template>
