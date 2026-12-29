<script>
// The whole text of a table's cell that is cut off (cut-text.js), in a small box beside it while one points at the cell or
// at the box. It listens once for every table of every screen; a long text is scrolled in the box, which stays low.
import { nextTick, onBeforeUnmount, onMounted, ref, shallowRef } from 'vue'

import { placeFieldCard, styleOfPlace } from '../debug/field-card.js'
import { cutTextAt } from './cut-text.js'

const REST = 250 // the pointer rests this long on a cell before its text is said, and may take as long to reach the box

export default {
  name: 'WholeText',

  setup(_props, { expose }) {
    expose({})
    const shown = shallowRef(null) // the cell and its text
    const box = ref(null)
    const place = ref({})
    const listening = new AbortController()
    let coming = 0

    const close = () => {
      clearTimeout(coming)
      shown.value = null
    }
    async function show(found) {
      shown.value = found
      place.value = { left: -10000, top: 0 } // measured out of sight first
      await nextTick()
      if (box.value && shown.value === found) {
        place.value = placeFieldCard(found.cell.getBoundingClientRect(), { width: box.value.offsetWidth, height: box.value.offsetHeight }, { width: window.innerWidth, height: window.innerHeight })
      }
    }
    function point({ target }) {
      clearTimeout(coming)
      if (box.value?.contains(target) || shown.value?.cell.contains(target)) {
        return
      }
      coming = setTimeout(() => {
        const found = cutTextAt(target)
        if (found) {
          show(found)
        } else {
          close()
        }
      }, REST)
    }
    // Scrolled below the pointer, or pressed: the text beside the cell would be another's.
    const leave = ({ target }) => target !== box.value && close()
    onMounted(() => {
      const { signal } = listening
      document.addEventListener('mouseover', point, { signal })
      document.addEventListener('scroll', leave, { signal, capture: true })
      document.addEventListener('pointerdown', leave, { signal, capture: true })
      document.addEventListener('keydown', close, { signal, capture: true })
    })
    onBeforeUnmount(() => {
      listening.abort()
      close()
    })
    return { shown, box, place, styleOfPlace }
  },
}
</script>

<template>
  <div v-if="shown" ref="box" class="whole-text" role="tooltip" :style="styleOfPlace(place)">{{ shown.text }}</div>
</template>
