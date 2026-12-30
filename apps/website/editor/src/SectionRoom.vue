<script>
// The room above and below the picked section, to pull at (PageCanvas.vue). Given `section`; `box`, where it stands; and
// `narrow`, whether the pieces stand below each other there, as on a phone. A pale stripe shows each room, and at its inner edge is a
// handle in the middle of the width: the plus between two sections stands at a quarter of it (SectionGaps.vue). The section is changed
// when the handle is let go: that is one step of undo and one drawing. By keyboard the handle is a slider.
import { computed, shallowRef, watch } from 'vue'
import { t, takeUp, useSide } from 'studio-kit'

import './section-room.css'
import { LAST_STEP, heightOf, nearestStep, stripesOf, withStep, wordFor } from './section-room.js'

// The step a key leads to from this one, undefined for a key that is none of a slider's.
const stepBy = (key, step) => ({ ArrowUp: step + 1, ArrowRight: step + 1, ArrowDown: step - 1, ArrowLeft: step - 1, Home: 0, End: LAST_STEP })[key]

export default {
  name: 'SectionRoom',
  props: { section: Object, box: Object, narrow: Boolean },

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const pulled = shallowRef(null) // { side, step }: what is pulled now, and how far
    const NAMES = { above: t('Room above'), below: t('Room below') }
    const heights = () => stripesOf(props.section, { usual: site.theme().room, width: props.box.right - props.box.left, isPhone: props.narrow })
    // The page is drawn a moment after a change: until then the lower stripe begins where it did.
    const drawn = shallowRef(heights())
    watch(() => props.box, () => (drawn.value = heights()))

    const stripes = computed(() => {
      if (site.language || site.nextPlace || site.awaited) { // the words of where something goes stand in the middle as well
        return []
      }
      const usual = site.theme().room
      return heights().map((one) => {
        const isPulled = pulled.value?.side === one.side
        const step = isPulled ? pulled.value.step : one.step
        const height = one.height + heightOf(step, usual, props.narrow) - heightOf(one.step, usual, props.narrow)
        const before = drawn.value.find(({ side }) => side === one.side)?.height ?? one.height
        const top = one.side === 'above' ? props.box.top : props.box.bottom - before
        return { side: one.side, step, name: NAMES[one.side], word: wordFor(step), isPulled, style: { top: `${top}px`, height: `${height}px` } }
      })
    })
    const choose = ({ id }, side, step, key = '') => {
      const section = site.sectionOf(id)
      const more = section && withStep(section, side, step)
      if (more && more[`room_${side}`] !== section[`room_${side}`]) {
        site.setSection(id, more, key)
      }
    }
    // Pulling down gives more room, above and below.
    function pull(event, { side, step: from }) {
      const { section, narrow } = props
      const usual = site.theme().room
      const height = heightOf(from, usual, narrow)
      const show = (step) => (pulled.value = { side, step })
      takeUp(event, {
        name: NAMES[side],
        start: () => show(from),
        move: (now) => show(nearestStep(height + now.clientY - event.clientY, usual, narrow)),
        drop: () => choose(section, side, pulled.value.step),
        end: () => (pulled.value = null),
      })
    }
    // A key that is not the handle's own goes on to the editor: Alt and an arrow move the section.
    function press(event, { side, step }) {
      const wanted = event.altKey || event.ctrlKey || event.metaKey ? undefined : stepBy(event.key, step)
      if (wanted !== undefined) {
        event.preventDefault()
        event.stopPropagation()
        choose(props.section, side, Math.min(Math.max(wanted, 0), LAST_STEP), `room_${side}`)
      }
    }
    return { stripes, pull, press, LAST_STEP, t }
  },
}
</script>

<template>
  <div v-for="one in stripes" :key="one.side" class="ws-room" :class="[one.side, {pulled: one.isPulled}]" :style="one.style">
    <b v-if="one.isPulled">{{ one.word }}</b>
    <i class="ws-room-handle" role="slider" tabindex="0" aria-orientation="vertical" aria-valuemin="0" :aria-valuemax="LAST_STEP" :aria-valuenow="one.step" :aria-valuetext="one.word" :aria-label="one.name" :title="t('{0}: pull to change it', one.name)" @pointerdown.stop="pull($event, one)" @click.stop @dblclick.stop @keydown="press($event, one)" />
  </div>
</template>
