<script>
// A picture somebody added, small, to choose with a click, and to delete.
import { FileThumb, StudioIcon, t } from 'studio-kit'

export default {
  name: 'OwnPicture',
  components: { FileThumb, StudioIcon },
  props: { picture: Object, chosen: Boolean },
  emits: ['choose', 'forget'],

  setup(_props, { expose }) {
    expose({})
    return { t }
  },
}
</script>

<template>
  <span class="ws-own"><button type="button" :class="{on: chosen}" :aria-pressed="chosen" :title="picture.name" @click="$emit('choose')"><FileThumb :file="picture.picture" /></button><button type="button" class="ws-forget" :title="t('Delete this picture')" :aria-label="t('Delete the picture {0}', picture.name)" @click="$emit('forget')"><StudioIcon name="x" :size="12" /></button></span>
</template>
