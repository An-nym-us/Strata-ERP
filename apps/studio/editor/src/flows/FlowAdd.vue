<script>
// The steps an automation can have, to drag to a place or to click.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import { takeUp } from '../kit/dragging.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { KINDS } from './flow-words.js'

export default {
  name: 'FlowAdd',
  components: { StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const offered = computed(() => KINDS.filter((kind) => board.offer.steps.includes(kind.does)))
    const drag = (event, kind) => board.dragStep && takeUp(event, board.dragStep({ kind: kind.does }, kind.label))
    return { board, offered, drag, t }
  },
}
</script>

<template>
  <p class="st-hint">{{ t('Drag one to its place, or click to put it behind the step you picked.') }}</p>
  <div class="st-works"><button v-for="kind in offered" :key="kind.does" type="button" @pointerdown="drag($event, kind)" @click="board.add(kind.does)"><StudioIcon :name="kind.icon" :size="24" /><b>{{ kind.label }}</b><small>{{ kind.hint }}</small></button></div>
</template>
