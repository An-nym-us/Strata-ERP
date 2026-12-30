<script>
// The ready looks as tiles, each in its own colours and letters: in the panel "Look" (EditLook.vue) and in the questions to a first
// website (SiteGuide.vue).
import { same, useSide } from 'studio-kit'

import { LOOKS, pictureAddress } from './looks.js'

export default {
  name: 'LookTiles',
  props: { theme: Object }, // the one there is now: the tile it is the same as is marked
  emits: ['chosen'],

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const lettersOf = (look) => (site.kit.fonts.find(([key]) => key === look.theme.heading) || ['', ''])[1]
    return { LOOKS, lettersOf, pictureAddress, same }
  },
}
</script>

<template>
  <div class="ws-looks"><button v-for="look in LOOKS" :key="look.theme.look" type="button" :class="{on: same(look.theme, theme)}" :aria-pressed="same(look.theme, theme)" :style="{background: look.theme.ground, color: look.theme.ink, fontFamily: lettersOf(look)}" @click="$emit('chosen', look.theme)"><img :src="pictureAddress(look.theme, 'fields')" alt="">{{ look.label }}</button></div>
</template>
