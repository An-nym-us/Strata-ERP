<script>
// A ready section, small, to put on the page with a click.
import { computed } from 'vue'
import { useSide } from 'studio-kit'

import { pictureAddress } from './looks.js'

export default {
  name: 'SectionTile',
  props: { ready: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const items = computed(() => props.ready.make().items)
    const picture = computed(() => (props.ready.background.startsWith('art:') ? pictureAddress(site.theme(), props.ready.background.slice(4)) : ''))
    const placeOf = (item) => ({ gridColumn: `${item.col} / span ${item.span}`, gridRow: `${item.row} / span ${item.rows}` })
    return { site, items, picture, placeOf }
  },
}
</script>

<template>
  <button type="button" class="ws-ready" @click="site.addSection(ready.make())"><span class="ws-small" :class="`on-${ready.background.split(':')[0]}`"><img v-if="picture" :src="picture" alt=""><i v-for="item in items" :key="item.id" :class="`a-${item.type}`" :style="placeOf(item)" /></span>{{ ready.label }}</button>
</template>
