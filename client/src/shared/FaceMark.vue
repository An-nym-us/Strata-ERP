<script>
// A person as a round mark: their picture where they have one, else their initials on a colour that is
// always theirs. `model` and `id` say whose picture it is; without them only the name is shown.
import { computed } from 'vue'

import { colorOf, initialsOf } from './appicon.js'
import { pictureOf } from './store.js'

export default {
  name: 'FaceMark',
  props: { name: String, model: String, id: Number },

  setup(props, { expose }) {
    expose({})
    const picture = computed(() => (props.model && props.id ? pictureOf(props.model, props.id) : 0))
    return { picture, colorOf, initialsOf }
  },
}
</script>

<template>
  <img v-if="picture" class="face" :src="`/api/files/${picture}/small`" :alt="name" :title="name">
  <span v-else class="face" :style="{background: colorOf(name || '')}" :title="name">{{ initialsOf(name || '') }}</span>
</template>
