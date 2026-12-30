<script>
// The box over the label of what is picked, in which another one is typed where it stands: Enter or a press elsewhere keeps it, Escape
// gives it up. It is one step to undo, however many letters it has. `box`: where the thing is; `page`: { width, fromRight } of the
// screen. With nothing in it a field has its own name again.
import { computed, onBeforeUnmount, onMounted, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import { useSide } from '../kit/own-side.js'
import { madeAs, withAttribute } from './changes.js'
import { shippedOf } from './naming.js'
import { samePlace } from './places.js'

const [LEAST, MOST, HEIGHT] = [160, 320, 32] // pixels
const NAMED = ['page', 'button', 'filter'] // what cannot be without a name: it would go by the one the program knows it by
const OF_BUTTON = 60 // letters on a button of Studio's own, as the server has it

export default {
  name: 'RenameHere',
  props: { box: Object, page: Object },

  setup(props, { expose }) {
    expose({})
    const screen = useSide()
    const { typing: home } = screen
    const { thing } = screen.draft
    const node = screen.pickedNode()
    const own = node.attrs.string || ''
    const usual = screen.fieldOf(node)?.label || ''
    const shipped = shippedOf(screen, home, 'string')
    const before = own || usual
    const typed = ref(before)
    const input = ref(null)
    const most = node.tag === 'button' && madeAs(screen.homes, home) ? OF_BUTTON : null

    // It begins where the label does, and stays on the screen.
    const place = computed(() => {
      const { left, top, right, bottom } = props.box
      const width = Math.min(MOST, Math.max(LEAST, right - left))
      const from = Math.max(0, Math.min(props.page.fromRight ? right - width : left, props.page.width - width))
      const isLow = bottom - top < 2 * HEIGHT
      return { left: `${from}px`, top: `${isLow ? (top + bottom - HEIGHT) / 2 : top}px`, width: `${width}px`, height: `${HEIGHT}px` }
    })

    let isDone = false
    const close = () => {
      isDone = true
      if (samePlace(screen.typing, home)) {
        screen.typing = null
      }
    }
    // Whether the screen it was typed for is open still: it may have been left meanwhile.
    const isOpen = () => screen.draft.thing === thing && Boolean(screen.address)
    const keep = () => {
      if (isDone) {
        return
      }
      close()
      const name = typed.value.trim()
      const next = name || !NAMED.includes(node.tag) ? name : shipped || own
      if (name !== before && next !== own && isOpen()) {
        const changesBefore = screen.wanted()
        screen.change((changes) => withAttribute(changes, home, 'string', next, shipped))
        screen.renamed(changesBefore, home)
      }
    }
    const onKey = (event) => {
      if (event.key === 'Escape') {
        close()
      } else if (event.key === 'Enter' && !event.isComposing && !event.repeat) {
        event.preventDefault() // it is not for whatever has the keys next
        keep()
      }
    }
    onMounted(() => {
      input.value.focus({ preventScroll: true })
      input.value.select()
    })
    onBeforeUnmount(keep) // something else was picked
    return { input, typed, usual, shipped, most, place, keep, onKey, t }
  },
}
</script>

<template>
  <input ref="input" class="st-rename" type="text" :value="typed" :style="place" :placeholder="usual || shipped" :maxlength="most" :aria-label="t('Label')" @input="typed = $event.target.value" @keydown="onKey" @blur="keep" @click.stop>
</template>
