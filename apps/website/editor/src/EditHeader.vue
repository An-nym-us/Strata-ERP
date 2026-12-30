<script>
// The panel for what stands above every page: the name, the menu, the button, and a notice. A picture of their own that somebody chooses
// beside the name is shown whole from the start.
import { computed } from 'vue'
import { PanelPart, StudioIcon, t, useSide } from 'studio-kit'

import MenuLines from './MenuLines.vue'
import PieceField from './PieceField.vue'
import { BUTTON, HEADER, NOTICE } from './menu-fields.js'
import { asLogo } from './pictures.js'

export default {
  name: 'EditHeader',
  components: { MenuLines, PanelPart, PieceField, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const shared = computed(() => site.draft.shared.content)
    // Changes one of them: { part: 'header' } or { part: 'notice' }.
    const set = (owner, more, key) => site.changeThing(owner, (thing) => ({ ...thing, ...more }), key)
    const setName = (more, key) => set({ part: 'header' }, { ...more, ...(more.art ? asLogo(shared.value.header, more.art) : {}) }, key)
    const nameFields = computed(() => HEADER.filter((field) => !field.when || field.when(shared.value.header)))
    return { site, shared, set, setName, nameFields, BUTTON, NOTICE, t }
  },
}
</script>

<template>
  <header class="st-head"><StudioIcon name="menu" :size="20" /><b>{{ t('Header and menu') }}</b><span class="st-kind">{{ t('on every page') }}</span></header>
  <PanelPart :title="t('Menu')"><MenuLines in-panel /></PanelPart>
  <PanelPart :title="t('Name')"><PieceField v-for="field in nameFields" :key="field.key" :data-field="field.key" everywhere :field="field" :of="shared.header" @set="({more, key}) => setName(more, key)" /></PanelPart>
  <PanelPart :title="t('Button')"><PieceField v-for="field in BUTTON" :key="field.key" :data-field="field.key" everywhere :field="field" :of="shared.header" @set="({more, key}) => set({part: 'header'}, more, key)" /></PanelPart>
  <PanelPart data-of="notice" :title="t('Notice above the page')" :folded="site.picked.part !== 'notice' && !shared.notice.title"><PieceField v-for="field in NOTICE" :key="field.key" :data-field="field.key" everywhere :field="field" :of="shared.notice" @set="({more, key}) => set({part: 'notice'}, more, key)" /></PanelPart>
</template>
