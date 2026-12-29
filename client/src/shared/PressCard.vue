<script>
// The small card of a pressed place in a calendar, a chart of time or a table of activities: beside the pointer on a
// computer, a sheet from the bottom on a phone. A press outside closes it.
import { nextTick, onBeforeUnmount, onMounted, onUpdated, ref, watch } from 'vue'

import { device } from './device.js'
import { besidePointer } from './popover.js'
import DialogBox from './DialogBox.vue'

export default {
  name: 'PressCard',
  components: { DialogBox },
  inheritAttrs: false,
  // and closes the card itself, so a press there is not one outside
  props: { at: Object, name: String, title: String, openers: String },
  emits: ['close'],

  setup(props, { emit, expose }) {
    expose({})
    const card = ref(null)
    const spot = ref({})
    const settle = () => {
      const next = card.value && props.at && besidePointer(card.value, props.at)
      if (next && (next.left !== spot.value.left || next.top !== spot.value.top)) {
        spot.value = next
      }
    }
    watch(
      () => props.at,
      async (at) => {
        // at once: what is typed in first would scroll the page to the card otherwise
        spot.value = at ? { left: `${at.x}px`, top: `${at.y}px` } : {}
        await nextTick()
        settle()
      },
      { immediate: true },
    )
    onUpdated(settle) // what it holds may have grown
    const away = (event) => {
      if (props.at && card.value && !card.value.contains(event.target) && !(props.openers && event.target.closest(props.openers))) {
        emit('close')
      }
    }
    onMounted(() => globalThis.addEventListener('pointerdown', away, true))
    onBeforeUnmount(() => globalThis.removeEventListener('pointerdown', away, true))
    return { device, card, spot }
  },
}
</script>

<template>
  <template v-if="device.phone">
    <DialogBox v-if="at" :key="name" :title="title" @close="$emit('close')"><div class="press-sheet"><slot /></div></DialogBox>
  </template>
  <transition v-else name="drop">
    <section v-if="at" :key="name" ref="card" class="record-card" role="dialog" :aria-label="title" :style="spot" v-bind="$attrs" @keydown.esc="$emit('close')">
      <h3>{{ title }}</h3>
      <slot />
    </section>
  </transition>
</template>
