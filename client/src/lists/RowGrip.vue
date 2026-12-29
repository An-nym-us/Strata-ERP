<script>
// The grip of a row whose place a person chooses (row-order.js): dragged with the mouse or a finger, or moved with the
// arrow keys. `move` says how many places the row goes, at once while it is dragged; `keep` that it stays there, `back` that
// it returns to where it was.
import { nextTick, ref } from 'vue'

import { dragFrom } from '../shared/drag.js'
import { t } from '../shared/texts.js'
import { placesTo } from './row-order.js'

export default {
  name: 'RowGrip',
  emits: ['move', 'keep', 'back'],

  setup(_props, { emit, expose }) {
    expose({})
    const held = ref(false)
    const pick = (press) => {
      const row = press.currentTarget.closest('tr')
      dragFrom(press, {
        start: () => (held.value = true),
        move(_x, y) {
          const rows = [...row.parentElement.children].filter((one) => one.querySelector('.row-grip'))
          const steps = placesTo(rows.map((one) => one.getBoundingClientRect()), rows.indexOf(row), y)
          if (steps) {
            emit('move', steps)
          }
        },
        drop() {
          held.value = false
          emit('keep')
        },
        cancel() {
          held.value = false
          emit('back')
        },
      })
    }
    const step = async (press, steps) => {
      const { currentTarget } = press
      emit('move', steps)
      emit('keep')
      await nextTick()
      currentTarget.focus() // a row that is put elsewhere loses it
    }
    return { held, pick, step, t }
  },
}
</script>

<template>
  <button class="row-grip" :class="{held}" type="button" :title="t('Drag to change the order')" :aria-label="t('Drag to change the order')" @click.stop @pointerdown.stop="pick" @keydown.up.prevent="step($event, -1)" @keydown.down.prevent="step($event, 1)">⠿</button>
</template>
