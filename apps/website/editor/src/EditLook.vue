<script>
// The panel for how the whole website looks: a ready look, or colours, letters, corners and room of one's own; and the way
// to what stands on every page.
import { computed } from 'vue'
import { PanelNumber, PanelPart, StudioIcon, same, t, useSide } from 'studio-kit'

import SiteLanguages from './SiteLanguages.vue'
import { COLOURS, LOOKS, READABLE, contrast, pictureAddress } from './looks.js'

export default {
  name: 'EditLook',
  components: { PanelNumber, PanelPart, SiteLanguages, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const theme = computed(() => site.theme())
    const isPale = computed(() => contrast(theme.value.ink, theme.value.ground) < READABLE)
    const own = (more, key) => site.setTheme({ ...more, look: 'own' }, key)
    const familyOf = (font) => (site.kit.fonts.find(([key]) => key === font) || ['', ''])[1]
    const nameOf = (family) => family.split(',')[0].replaceAll("'", '')
    const PARTS = [['header', 'menu', t('Header and menu')], ['notice', 'words', t('Notice above the page')], ['footer', 'section', t('Footer')]]
    const LETTERS = [['heading', t('Headings')], ['text', t('Everything else')]]
    return { site, theme, isPale, own, familyOf, nameOf, same, pictureAddress, COLOURS, LOOKS, PARTS, LETTERS, t }
  },
}
</script>

<template>
  <p class="st-hint">{{ t('What you change here changes on every page, once it is published.') }}</p>
  <PanelPart :title="t('Ready looks')"><div class="ws-looks"><button v-for="look in LOOKS" :key="look.theme.look" type="button" :class="{on: same(look.theme, theme)}" :aria-pressed="same(look.theme, theme)" :style="{background: look.theme.ground, color: look.theme.ink, fontFamily: familyOf(look.theme.heading)}" @click="site.setTheme(look.theme)"><img :src="pictureAddress(look.theme, 'hills')" alt="">{{ look.label }}</button></div></PanelPart>
  <PanelPart :title="t('Colours')">
    <div class="ws-colours"><label v-for="[key, words] in COLOURS" :key="key"><input type="color" :value="theme[key]" @input="own({[key]: $event.target.value.toLowerCase()}, `colour ${key}`)">{{ words }}</label></div>
    <p v-if="isPale" class="st-warning">{{ t('Words are hard to read on this page colour. Make one of the two darker or lighter.') }}</p>
  </PanelPart>
  <PanelPart :title="t('Letters')"><label v-for="[key, words] in LETTERS" :key="key" class="st-row"><span class="st-label">{{ words }}</span>
    <select :value="theme[key]" :style="{fontFamily: familyOf(theme[key])}" @change="own({[key]: $event.target.value})"><option v-for="[font, family] in site.kit.fonts" :key="font" :value="font" :style="{fontFamily: family}">{{ nameOf(family) }}</option></select></label></PanelPart>
  <PanelPart :title="t('Corners and room')">
    <PanelNumber slides unit=" px" :label="t('Round corners')" :most="40" :model-value="theme.corner" @update:model-value="own({corner: $event}, 'corner')" />
    <PanelNumber slides unit=" px" :label="t('Room above and below sections')" :least="16" :most="96" :model-value="theme.room" @update:model-value="own({room: $event}, 'room')" />
  </PanelPart>
  <SiteLanguages />
  <PanelPart :title="t('On every page')"><button v-for="[part, icon, words] in PARTS" :key="part" type="button" class="st-choice" @click="site.pickPart(part)"><StudioIcon :name="icon" />{{ words }}</button></PanelPart>
</template>
