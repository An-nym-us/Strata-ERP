<script>
// A value that opens something where it is read: the page, the letter or the call it stands for (addresses.js), or the plain
// text where it stands for none. What is given between its tags is drawn in place of the text.
import { computed } from 'vue'

import { linkTo } from '../shared/addresses.js'

export default {
  name: 'ValueLink',
  props: { kind: String, value: String },

  setup(props, { expose }) {
    expose({})
    const address = computed(() => linkTo(props.kind, props.value))
    // A page opens beside this one, and learns nothing of where it was opened from.
    const beside = computed(() => (props.kind === 'url' ? { target: '_blank', rel: 'noopener noreferrer' } : {}))
    return { address, beside }
  },
}
</script>

<template>
  <a v-if="address" class="value-link" :href="address" v-bind="beside" dir="auto" draggable="false" @click.stop @keydown.enter.stop><slot>{{ value }}</slot></a>
  <template v-else>{{ value }}</template>
</template>
