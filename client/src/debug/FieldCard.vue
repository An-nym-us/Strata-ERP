<script>
// The debug card of one field, around a form label or a list column header: pointing at it or
// focusing it shows the field's facts when debug mode is on, and leaving it or Escape hides them.
import { nextTick, onBeforeUnmount, ref, watch } from 'vue'

import { debugMode } from './debug-mode.js'
import { placeFieldCard, styleOfPlace } from './field-card.js'
import FieldFacts from './FieldFacts.vue'

let cardCount = 0

export default {
  name: 'FieldCard',
  components: { FieldFacts },

  props: {
    field: { type: Object, required: true },
    attrs: { type: Object, default: () => ({}) },
    model: { type: String, default: '' },
    tag: { type: String, default: 'span' },
    help: { type: String, default: '' },
  },

  setup(_props, { expose }) {
    expose({})
    const open = ref(false)
    const trigger = ref(null)
    const card = ref(null)
    const place = ref({ left: -10000, top: 0 })
    cardCount += 1
    const id = `field-card-${cardCount}`

    let listening = null // what ends the listening of an open card
    function closeCard() {
      if (!open.value) {
        return
      }
      open.value = false
      listening.abort()
    }
    function pressKey(event) {
      if (!open.value || event.key !== 'Escape') {
        return
      }
      event.preventDefault()
      event.stopPropagation()
      closeCard()
    }
    // Escape, scrolling and resizing are noticed wherever they happen while the card is open.
    function listen() {
      listening = new AbortController()
      if (typeof window !== 'undefined' && typeof window.addEventListener === 'function') {
        const { signal } = listening
        window.addEventListener('keydown', pressKey, { capture: true, signal })
        window.addEventListener('scroll', closeCard, { capture: true, signal })
        window.addEventListener('resize', closeCard, { signal })
      }
    }
    // The card is shown off screen for one tick, measured, then put beside its trigger.
    function measureCard() {
      const anchor = trigger.value
      const box = card.value
      if (!anchor || !box || typeof window === 'undefined') {
        return
      }
      place.value = placeFieldCard(
        anchor.getBoundingClientRect(),
        { width: box.offsetWidth, height: box.offsetHeight },
        { width: window.innerWidth, height: window.innerHeight },
      )
    }
    async function showCard() {
      if (!debugMode.on || open.value) {
        return
      }
      open.value = true
      listen()
      await nextTick()
      if (open.value) {
        measureCard()
      }
    }
    const enterCard = () => showCard()
    const focusCard = () => showCard()
    const leaveCard = () => closeCard()
    const blurCard = () => closeCard()
    watch(
      () => debugMode.on,
      (on) => {
        if (!on) {
          closeCard()
        }
      },
    )
    onBeforeUnmount(closeCard)
    return { open, trigger, card, place, styleOfPlace, id, debugMode, enterCard, leaveCard, focusCard, blurCard, pressKey }
  },
}
</script>

<template>
  <component
    :is="tag" ref="trigger" class="field-card-anchor" :tabindex="debugMode.on ? 0 : null" :title="debugMode.on ? null : help || null"
    :aria-describedby="open && debugMode.on ? id : null" @mouseenter="enterCard" @mouseleave="leaveCard" @focusin="focusCard" @focusout="blurCard"
  >
    <slot />
    <Teleport to="body">
      <div v-if="open && debugMode.on" :id="id" ref="card" class="field-card" role="tooltip" :style="styleOfPlace(place)">
        <FieldFacts :field="field" :attrs="attrs" :model="model" />
      </div>
    </Teleport>
  </component>
</template>
