<script>
// An app as the home screen shows it: its picture, or the first letter of its name.
import AppIcon from '@client/shared/AppIcon.vue'

export default {
  name: 'AppPicture',
  components: { AppIcon },
  props: { icon: String, name: String },

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <span class="st-app-picture"><AppIcon :icon="icon" :name="name.trim() || '?'" /></span>
</template>
