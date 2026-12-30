<script>
// One card of an automation: what it starts with, or a step. It is a button: picked by a click or the keyboard, and dragged.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { START, cardWords, kindOf, onlyWords, startWords } from './flow-words.js'

const MARKS = { done: 'tick', yes: 'tick', no: 'tick', left: 'x', failed: 'x' }

export default {
  name: 'FlowCard',
  components: { StudioIcon },
  props: { step: { type: Object, default: null } },

  // step: null for the start
  setup(props, { expose }) {
    expose({})
    const board = useSide()
    const id = computed(() => props.step?.id || 'start')
    const kind = computed(() => (props.step ? kindOf(props.step) : START))
    const words = computed(() => {
      const { start } = board.flow
      return props.step ? cardWords(props.step, board.names) : { title: startWords(start, board.names), more: onlyWords(start.only, board.names) }
    })
    const how = computed(() => board.stateOf(id.value))
    const mark = computed(() => MARKS[how.value] || '')
    const why = computed(() => (how.value === 'failed' ? board.result.told.trouble.why : ''))
    return { board, id, kind, words, how, mark, why, t }
  },
}
</script>

<template>
  <button type="button" class="fl-card" :class="[how, {picked: board.picked === id && !board.looking}]" :data-card="id" :aria-pressed="board.picked === id" :style="{'--tone': `var(${kind.tone})`}">
    <i><StudioIcon :name="kind.icon" :size="18" /></i>
    <span><small class="fl-does">{{ kind.label }}</small><b v-if="words.title !== kind.label">{{ words.title }}</b><small v-if="words.more">{{ words.more }}</small><em v-if="why">{{ why }}</em></span>
    <u v-if="mark" class="fl-mark"><StudioIcon :name="mark" :size="12" /></u>
  </button>
</template>
