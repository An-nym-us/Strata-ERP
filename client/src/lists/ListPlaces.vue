<script>
// Which records a list shows, "1-80", as a button that becomes a box to type others in: "100-500", or "500" for one record. A cross
// beside them leads back to all of them. What the places mean is ranges.js's to say; what names none leaves the list as it was.
import { nextTick, ref } from 'vue'

import { t } from '../shared/texts.js'
import { readRange } from './ranges.js'

export default {
  name: 'ListPlaces',
  props: { words: String, chosen: Boolean }, // chosen: the list was asked for these places, and has others
  emits: ['choose', 'leave'],

  setup(props, { emit, expose }) {
    expose({})
    const root = ref(null)
    const typed = ref(null) // what stands in the box, null without one
    const point = async (selector) => {
      await nextTick()
      const element = root.value?.querySelector(selector)
      element?.focus()
      element?.select?.()
    }
    const begin = () => {
      typed.value = props.words
      return point('.places-box')
    }
    // Enter and Escape leave the keyboard where it was; a press somewhere else takes what was typed as well.
    const end = (isTaken, byKey) => {
      const text = typed.value
      if (text === null) {
        return null // the box that goes says that it lost the keyboard
      }
      typed.value = null
      if (isTaken && text !== props.words && readRange(text)) {
        emit('choose', text)
      }
      return byKey ? point('.places') : null
    }
    return { root, typed, begin, end, t }
  },
}
</script>

<template>
  <span ref="root" class="places-part">
    <input v-if="typed !== null" v-model="typed" class="places-box" type="text" autocomplete="off" enterkeyhint="go" :style="{'--letters': Math.max(typed.length, 7)}" :aria-label="t('Records to show, like 100-500')" @keydown.enter.prevent="end(true, true)" @keydown.esc.prevent.stop="end(false, true)" @blur="end(true, false)">
    <button v-else class="places" :class="{chosen}" type="button" :title="t('Type which records to show, like 100-500')" :aria-label="t('Records {0}. Type which to show, like 100-500', words)" @click="begin">{{ words }}</button>
    <button v-if="chosen && typed === null" class="places-all" type="button" :title="t('Show all records')" :aria-label="t('Show all records')" @click="$emit('leave')">×</button>
  </span>
</template>
