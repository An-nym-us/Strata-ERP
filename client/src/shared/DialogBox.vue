<script>
// A sheet over the screen with a title, something to do, and its buttons at the foot. Escape, the
// cross and a press beside it close it, unless it is busy. On a phone it comes up from the bottom, where the thumb
// is, and is also dragged down or closed by the phone's Back (sheets.js).
import { onBeforeUnmount, onMounted, ref, useId } from 'vue'

import { useSheet } from './sheets.js'
import { t } from './texts.js'

export default {
  name: 'DialogBox',
  // of a computer's screen
  props: { title: String, wide: Boolean, tall: Boolean, busy: Boolean, question: Boolean, middle: Boolean },
  emits: ['close'],

  setup(props, { emit, expose }) {
    expose({})
    const card = ref(null)
    const before = document.activeElement
    const words = useId()
    const { leaving, leave, dragging, dragStart, dragMove, dragEnd } = useSheet(card, () => emit('close'), () => props.busy)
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
    return { card, words, round, leaving, leave, dragging, dragStart, dragMove, dragEnd, t }
  },
}
</script>

<template>
  <teleport to="body">
    <div class="dialog-ground" :class="{leaving}" @pointerdown.self="leave" @keydown.esc.stop="leave" @keydown.tab="round">
      <!--
        Its head is dragged by the pointer events: that a finger moves on it is no scrolling, or a flick would glide on and
        the browser would take the next tap for the one that stops it.
      -->
      <section ref="card" class="dialog" :class="{wide, tall, middle, dragging}" :role="question ? 'alertdialog' : 'dialog'" aria-modal="true" :aria-label="title" :aria-describedby="question ? words : null" tabindex="-1">
        <header class="dialog-head" @touchmove.prevent @pointerdown="dragStart" @pointermove="dragMove" @pointerup="dragEnd" @pointercancel="dragEnd"><h2>{{ title }}</h2><button class="tag-x" type="button" :disabled="busy" :aria-label="t('Close')" @click="leave">×</button></header>
        <div :id="words" class="dialog-body"><slot /></div>
        <footer v-if="$slots.foot" class="dialog-foot"><slot name="foot" /></footer>
      </section>
    </div>
  </teleport>
</template>
