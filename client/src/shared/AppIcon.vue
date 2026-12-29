<script>
// An app's icon: the picture it ships (`icon`, a data: address the server sent), or else the first letter of
// its name on a colour of its own.
import { colorOf } from './appicon.js'

export default {
  name: 'AppIcon',
  props: { icon: { type: String, default: '' }, name: { type: String, required: true } },

  setup(_props, { expose }) {
    expose({})
    return { colorOf }
  },
}
</script>

<template>
  <img v-if="icon" class="app-picture" :src="icon" alt="" draggable="false">
  <span v-else aria-hidden="true" :style="{background: colorOf(name)}">{{ name.slice(0, 1) }}</span>
</template>
