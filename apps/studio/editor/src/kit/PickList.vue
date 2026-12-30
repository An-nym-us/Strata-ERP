<script>
// What stands on a page, a screen, a document or a dashboard, to be picked without a pointer. It is folded, as most people click the
// thing itself. `things`: [{ key, label, icon, depth }], depth: in how many of the others it stands; it says `pick` with one of them.
import { t } from '@client/shared/texts.js'
import PanelPart from './PanelPart.vue'
import StudioIcon from './StudioIcon.vue'

export default {
  name: 'PickList',
  components: { PanelPart, StudioIcon },
  props: { things: Array },
  emits: ['pick'],

  setup(_props, { expose }) {
    expose({})
    return { t }
  },
}
</script>

<template>
  <PanelPart v-if="things.length" :title="t('Or choose it from a list')" folded>
    <div class="st-offers"><button v-for="one in things" :key="one.key" type="button" class="st-choice" :style="{paddingInlineStart: `${10 + 12 * one.depth}px`}" @click="$emit('pick', one)"><StudioIcon :name="one.icon" :size="15" />{{ one.label }}</button></div>
  </PanelPart>
</template>
