<script>
// A sheet over the screen with a title, something to do, and its buttons at the foot. Escape, the
// cross and a press beside it close it, unless it is busy.
import { onBeforeUnmount, onMounted, ref } from 'vue'

export default {
  name: 'DialogBox',
  props: { title: String, wide: Boolean, tall: Boolean, busy: Boolean },
  emits: ['close'],
  setup(props, { emit }) {
    const card = ref(null)
    const before = document.activeElement
    const close = () => !props.busy && emit('close')
    // The Tab key stays inside.
    const round = (event) => {
      const places = [...card.value.querySelectorAll('button, input, select, textarea, a[href]')].filter((one) => !one.disabled && one.offsetParent)
      const [first, last] = [places[0], places[places.length - 1]]
      if (document.activeElement === (event.shiftKey ? first : last)) {
        event.preventDefault()
        ;(event.shiftKey ? last : first).focus()
      }
    }
    onMounted(() => card.value.contains(document.activeElement) || card.value.focus())
    onBeforeUnmount(() => before && before.focus && before.focus())
    return { card, close, round }
  },
}
</script>

<template>
<teleport to="body">
  <div class="dialog-ground" @pointerdown.self="close" @keydown.esc.stop="close" @keydown.tab="round">
    <section ref="card" class="dialog" :class="{ wide, tall }" role="dialog" aria-modal="true" :aria-label="title" tabindex="-1">
      <header class="dialog-head"><h2>{{ title }}</h2><button class="tag-x" type="button" :disabled="busy" :aria-label="t('Close')" @click="close">×</button></header>
      <div class="dialog-body"><slot></slot></div>
      <footer class="dialog-foot"><slot name="foot"></slot></footer>
    </section>
  </div>
</teleport>
</template>
