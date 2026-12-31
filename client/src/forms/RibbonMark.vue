<script>
// A word that hangs from the top of a form, such as "Archived": <widget name="web_ribbon" title="..." bg_color="text-bg-danger"/>.
import { computed } from 'vue'

export default {
  name: 'RibbonMark',
  props: { title: String, colour: String },

  setup(props, { expose }) {
    expose({})
    // The tone by the colour's name in such views (text-bg-danger, bg-danger); without one it is a good thing that is said.
    const tone = computed(() => (/bg-(danger|warning|success|info)$/u.exec(props.colour || '') || [])[1] || 'success')
    return { tone }
  },
}
</script>

<template>
  <div v-if="title" class="ribbon" :class="tone">{{ title }}</div>
</template>
