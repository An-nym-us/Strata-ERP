<script>
// One of Studio's icons (icons.js), in the colour of the words beside it.
import { ICONS } from './icons.js'

export default {
  name: 'StudioIcon',
  props: { name: String, size: { type: Number, default: 16 } },

  setup(_props, { expose }) {
    expose({})
    return { ICONS }
  },
}
</script>

<template>
  <svg class="st-icon" viewBox="0 0 24 24" :width="size" :height="size" aria-hidden="true"><path :d="ICONS[name]" /></svg>
</template>
