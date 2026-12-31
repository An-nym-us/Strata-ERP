<script>
// A small lock beside the name of a page that is not for everybody, with words for who cannot see it; nothing beside any other.
import { computed } from 'vue'
import { StudioIcon } from 'studio-kit'

import { saidOfLock } from './opening.js'

export default {
  name: 'PageLock',
  components: { StudioIcon },
  props: { page: Object },

  setup(props, { expose }) {
    expose({})
    return { said: computed(() => saidOfLock(props.page)) }
  },
}
</script>

<template>
  <span v-if="said" class="ws-lock" :title="said"><StudioIcon name="lock" :size="13" /><span class="ws-unseen">{{ said }}</span></span>
</template>
