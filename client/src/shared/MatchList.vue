<script>
// The matches under a box that finds records by typing (matches.js). They lie over everything else, a window too, so that
// nothing cuts them off, and above the box where there is more room. Before enough letters are typed it says how many are wanted.
import { onBeforeUnmount, onMounted, ref } from 'vue'

import { formatNumber } from '../server/moments.js'
import { underBox } from './popover.js'
import { t } from './texts.js'

export default {
  name: 'MatchList',
  props: { matches: Object }, // the state of useMatches
  emits: ['pick'],

  setup(props, { emit, expose }) {
    expose({})
    const list = ref(null)
    // Told anew before every picture drawn, as the box may move: with the page, or with a sheet that is still on its way up.
    let next = 0
    const follow = () => {
      const { parentElement, scrollHeight, offsetHeight, clientHeight, style } = list.value
      Object.assign(style, underBox(parentElement.getBoundingClientRect(), scrollHeight + offsetHeight - clientHeight))
      next = requestAnimationFrame(follow)
    }
    onMounted(() => {
      list.value.showPopover()
      follow()
    })
    onBeforeUnmount(() => cancelAnimationFrame(next))
    return { list, pick: (pair) => emit('pick', pair), formatNumber, t }
  },
}
</script>

<template>
  <div ref="list" class="rel-list" popover="manual">
    <div v-if="matches.wants" class="muted rel-wants" role="status">{{ t('Letters to type before it is searched: {0}', formatNumber(matches.wants)) }}</div>
    <div v-for="(pair, at) in matches.found" :key="pair[0]" class="rel-item" :class="{on: at === matches.at}" @mousedown.prevent="pick(pair)">{{ pair[1] }}</div>
  </div>
</template>
