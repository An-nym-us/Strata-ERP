<script>
// Who needs a thing, a line for each with its app's picture (screens/needs.js, or a side's own needs()).
import AppIcon from '@client/shared/AppIcon.vue'
import StudioIcon from './StudioIcon.vue'

export default {
  name: 'NeedLines',
  components: { AppIcon, StudioIcon },
  // `icon` of a line: a sign of Studio's, where it is no app that needs it
  props: { lines: Array },

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <ul class="st-needs"><li v-for="line in lines" :key="line.key" :class="{stops: line.stops}"><span v-if="line.icon" class="st-sign"><StudioIcon :name="line.icon" :size="16" /></span><AppIcon v-else :name="line.app" /><span>{{ line.words }}</span></li></ul>
</template>
