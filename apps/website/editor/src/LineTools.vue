<script>
// The buttons beside the bar of looks while words of a line are typed on the page (WordTools.vue): one more line, up, down and away. For
// fingers, and for everybody who does not think of Enter. `acts` says which of them can be pressed (typing-lines.js).
import { StudioIcon, t } from 'studio-kit'

export default {
  name: 'LineTools',
  components: { StudioIcon },
  props: { acts: Object },
  emits: ['act'],

  setup(_props, { expose }) {
    expose({})
    return { buttons: [['more', 'plus', t('One more')], ['up', 'up', t('Up')], ['down', 'down', t('Down')], ['away', 'trash', t('Remove')]] }
  },
}
</script>

<template>
  <span class="ws-line-tools"><button v-for="[act, icon, label] in buttons" :key="act" type="button" :title="label" :disabled="!acts[act]" @click="$emit('act', act)"><StudioIcon :name="icon" /></button></span>
</template>
