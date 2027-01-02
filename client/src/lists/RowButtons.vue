<script>
// The buttons that stand among the columns of a list, in a row of it or on its card: each a picture (icon="...") or words, with
// its help="..." as its tip, and as its name where it has no words. A press is the button's alone: the row under it does not open.
import { computed, ref } from 'vue'

import { oneAtATime } from '../shared/one-at-a-time.js'
import { holds } from '../views/pyexpr.js'
import StatIcon from '../forms/StatIcon.vue'

export default {
  name: 'RowButtons',
  components: { StatIcon },
  // values: what a button's invisible="..." may name; press(node): what a press does
  props: { buttons: Array, values: Object, press: Function, disabled: Boolean },

  setup(props, { expose }) {
    expose({})
    const busy = ref(false)
    const shown = computed(() => props.buttons.filter(({ attrs }) => !holds(attrs.invisible, props.values)))
    const pressOnce = oneAtATime((node) => props.press(node), busy)
    return { busy, shown, pressOnce }
  },
}
</script>

<template>
  <span v-if="shown.length" class="row-buttons" @click.stop @pointerdown.stop>
    <button v-for="node in shown" :key="buttons.indexOf(node)" class="btn row-button" type="button" :disabled="disabled || busy" :title="node.attrs.help || null" :aria-label="node.attrs.string ? null : node.attrs.help || node.attrs.name" @click="pressOnce(node)"><StatIcon v-if="node.attrs.icon" :node="node" /><template v-if="node.attrs.string || !node.attrs.icon">{{ node.attrs.string || node.attrs.help || node.attrs.name }}</template></button>
  </span>
</template>
