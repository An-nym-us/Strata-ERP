<script>
// The menu of what is picked on a page, at the pointer or under the "…" of its bar. `entries`: [{ key, icon, label, keys, run, off,
// apart }], `keys` being what to press instead, for people to read, and `apart` a line before it; `at`: { x, y } in the window. It says
// `close` when an entry was chosen, on Escape and on a press beside it, and the focus goes back to where it was. What is pressed in it is
// its own: no key reaches the frame.
import { onBeforeUnmount, onMounted, ref } from 'vue'

import StudioIcon from './StudioIcon.vue'
import { plainly } from './finding.js'

const EDGE = 8 // pixels that stay free at each edge of the window

export default {
  name: 'ThingMenu',
  components: { StudioIcon },
  props: { entries: Array, at: Object },
  emits: ['close'],

  setup(props, { emit, expose }) {
    expose({})
    const menu = ref(null)
    const place = ref({ left: 0, top: 0 })
    const before = document.activeElement
    const giveBack = () => {
      document.activeElement?.blur()
      before?.focus?.({ preventScroll: true })
    }
    // Beside the pointer, and on its other side where the window ends.
    const placeIt = () => {
      const { offsetWidth: width, offsetHeight: height } = menu.value
      const { x, y } = props.at
      const isLeftwards = getComputedStyle(menu.value).direction === 'rtl'
      const within = (from, most) => Math.max(EDGE, Math.min(from, most - EDGE))
      place.value = { left: within(isLeftwards ? x - width : x, innerWidth - width), top: within(y + height > innerHeight - EDGE ? y - height : y, innerHeight - height) }
    }
    const goTo = (nth) => menu.value.children[nth]?.focus()
    // The focus is back before the entry does its work, which may want it.
    const choose = (entry) => {
      if (!entry.off) {
        giveBack()
        emit('close')
        entry.run()
      }
    }
    // The next entry that begins with this letter, from the one behind `at` round to it again.
    const beginningWith = (letter, at) => {
      const count = props.entries.length
      const turns = Array.from({ length: count }, (_, nth) => (at + 1 + nth) % count)
      return turns.find((nth) => plainly(props.entries[nth].label).startsWith(plainly(letter)))
    }
    const onKey = (event) => {
      event.stopPropagation()
      const count = props.entries.length
      const at = [...menu.value.children].indexOf(document.activeElement)
      const isLetter = event.key.length === 1 && event.key !== ' ' && !event.ctrlKey && !event.metaKey && !event.altKey
      const next = isLetter ? beginningWith(event.key, at) : { ArrowDown: (at + 1) % count, ArrowUp: (Math.max(at, 0) + count - 1) % count, Home: 0, End: count - 1 }[event.key]
      if (event.key === 'Escape' || event.key === 'Tab') {
        event.preventDefault()
        emit('close')
      } else if (next !== undefined) {
        event.preventDefault()
        goTo(next)
      }
    }
    const listening = new AbortController()
    onMounted(() => {
      placeIt()
      goTo(0)
      const { signal } = listening
      addEventListener('pointerdown', (event) => menu.value.contains(event.target) || emit('close'), { capture: true, signal })
      addEventListener('resize', placeIt, { signal }) // as when the keyboard of a phone goes away
    })
    onBeforeUnmount(() => {
      listening.abort()
      if (menu.value.contains(document.activeElement)) {
        giveBack()
      }
    })
    return { menu, place, choose, onKey }
  },
}
</script>

<template>
  <teleport to="body">
    <div ref="menu" class="st-thing-menu" role="menu" :style="{left: `${place.left}px`, top: `${place.top}px`}" @keydown="onKey" @contextmenu.prevent>
      <button v-for="entry in entries" :key="entry.key" type="button" role="menuitem" tabindex="-1" :class="{apart: entry.apart}" :aria-disabled="Boolean(entry.off)" @click="choose(entry)"><StudioIcon :name="entry.icon" /><span>{{ entry.label }}</span><small v-if="entry.keys">{{ entry.keys }}</small></button>
    </div>
  </teleport>
</template>
