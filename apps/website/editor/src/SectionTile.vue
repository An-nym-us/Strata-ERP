<script>
// A ready section, small, to put on the page with a click or drag to its place: its pieces, and what stands behind them. A finger
// scrolls the panel with it, and a tap is a click.
import { computed } from 'vue'
import { takeUp, useSide } from 'studio-kit'

import { pictureAddress } from './looks.js'

export default {
  name: 'SectionTile',
  props: { ready: Object },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const made = computed(() => props.ready.make())
    const picture = computed(() => (props.ready.background.startsWith('art:') ? pictureAddress(site.theme(), props.ready.background.slice(4), site.own) : ''))
    const placeOf = (item) => ({ gridColumn: `${item.col} / span ${item.span}`, gridRow: `${item.row} / span ${item.rows}` })
    const drag = (event) => site.sectionDrag && event.pointerType !== 'touch' && takeUp(event, site.sectionDrag(props.ready.make(), props.ready.label))
    return { site, made, picture, placeOf, drag }
  },
}
</script>

<template>
  <button type="button" class="ws-ready" @pointerdown="drag" @click="site.addSection(ready.make())"><span class="ws-small" :class="[`on-${ready.background.split(':')[0]}`, {mixed: made.mix}]"><img v-if="picture" :src="picture" alt="" draggable="false"><b v-if="made.figure" :style="{'--sign': `url(/site/assets/figure/${made.figure}.svg)`}" /><i v-for="item in made.items" :key="item.id" :class="`a-${item.type}`" :style="placeOf(item)" /></span>{{ ready.label }}</button>
</template>
