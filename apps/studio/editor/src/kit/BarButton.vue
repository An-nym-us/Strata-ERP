<script>
// A button of the bar, or a line of its menu: a sign, and its words where there is room. Without them they are still its name and its tip.
import StudioIcon from './StudioIcon.vue'

export default {
  name: 'BarButton',
  components: { StudioIcon },
  // act: { icon, label, tip: where it says more than the label, isOn, says: what a screen reader is told of it, run() }
  props: { act: Object, words: Boolean },

  setup(_props, { expose }) {
    expose({})
    return {}
  },
}
</script>

<template>
  <button type="button" :class="{on: act.isOn}" :title="act.tip || act.label" :aria-label="act.label" v-bind="act.says" @click="act.run"><StudioIcon :name="act.icon" /><span v-if="words">{{ act.label }}</span></button>
</template>
