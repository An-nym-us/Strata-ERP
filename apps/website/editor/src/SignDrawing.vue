<script>
// One of the website's signs as it is drawn on the page, in the colour of the words around it. The kit brings the line of each, so no
// file is asked for. It says nothing to who cannot see it.
import { computed } from 'vue'
import { useSide } from 'studio-kit'

import './icon-choice.css' // also the look of what it is chosen with

export default {
  name: 'SignDrawing',
  props: { name: String },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const line = computed(() => site.kit.icon_lines?.[props.name] || '')
    return { line }
  },
}
</script>

<template>
  <svg class="ws-sign" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path :d="line" /></svg>
</template>
