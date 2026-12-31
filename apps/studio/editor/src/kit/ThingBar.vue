<script>
// The small bar at what is picked on a page: its sign and name, by which it is dragged, what is done to it most often, and "…" for all
// the rest. It places itself (bar-place.js) and is drawn within the page. `acts`: [{ key, icon, label, run, off, said }], `said` being words
// beside the sign; `box` and `page` as
// barPlace() wants them, and `others`, where the page says what else can be pressed on it; `narrow`, on a small page: the name and "…"
// alone. It says `take` when the name is pressed, and `more`, each with the event.
import { computed, onMounted, onUpdated, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import StudioIcon from './StudioIcon.vue'
import { barPlace } from './bar-place.js'

export default {
  name: 'ThingBar',
  components: { StudioIcon },
  props: { icon: String, name: String, acts: Array, box: Object, page: Object, others: Array, fromRight: Boolean, narrow: Boolean },
  emits: ['take', 'more'],

  setup(props, { expose }) {
    expose({})
    const bar = ref(null)
    const size = ref({ width: 0, height: 0 })
    const measure = () => {
      const { offsetWidth: width, offsetHeight: height } = bar.value
      if (width !== size.value.width || height !== size.value.height) {
        size.value = { width, height }
      }
    }
    onMounted(measure)
    onUpdated(measure)
    const place = computed(() => barPlace(props.box, size.value, props.page, props.fromRight, props.others))
    const shown = computed(() => (props.narrow ? [] : props.acts))
    // One stop for the Tab key: the button that had the focus last. The arrows go between them.
    const last = ref(0)
    const stop = computed(() => Math.min(last.value, shown.value.length + 1))
    const onKey = (event) => {
      const buttons = [...bar.value.children]
      const onward = getComputedStyle(bar.value).direction === 'rtl' ? -1 : 1
      const next = { ArrowRight: stop.value + onward, ArrowLeft: stop.value - onward, Home: 0, End: buttons.length - 1 }[event.key]
      if (next === undefined || event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) {
        return
      }
      event.preventDefault()
      event.stopPropagation() // it is not what is picked that moves
      last.value = (next + buttons.length) % buttons.length
      buttons[last.value].focus()
    }
    // The pointer takes no focus: the arrow keys go on moving what is picked. What was typed in the panel is done with all the same.
    const leaveFocus = () => {
      if (!bar.value.contains(document.activeElement)) {
        document.activeElement?.blur()
      }
    }
    return { bar, place, shown, stop, onKey, leaveFocus, t }
  },
}
</script>

<template>
  <div ref="bar" class="st-thing-bar" role="toolbar" :aria-label="name" :style="{left: `${place.left}px`, top: `${place.top}px`}" @keydown="onKey" @mousedown.prevent="leaveFocus">
    <button type="button" class="st-thing-name" :tabindex="stop === 0 ? 0 : -1" @pointerdown="$emit('take', $event)"><StudioIcon :name="icon" /><span>{{ name }}</span></button>
    <button v-for="(act, nth) in shown" :key="act.key" type="button" :tabindex="stop === nth + 1 ? 0 : -1" :aria-disabled="Boolean(act.off)" :title="act.label" :aria-label="act.label" @click="act.off || act.run()"><StudioIcon :name="act.icon" /><span v-if="act.said">{{ act.said }}</span></button>
    <button type="button" :tabindex="stop === shown.length + 1 ? 0 : -1" aria-haspopup="menu" :title="t('More')" :aria-label="t('More')" @click="$emit('more', $event)"><StudioIcon name="more" /></button>
  </div>
</template>
