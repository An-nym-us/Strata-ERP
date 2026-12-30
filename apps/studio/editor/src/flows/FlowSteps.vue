<script>
// The steps of one list, from top to bottom, with a line into each and a place between them where another one can be let go; a question
// holds two such lists beside each other, and the lines come together again below them.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import { useSide } from '../kit/own-side.js'
import FlowCard from './FlowCard.vue'
import { ANSWERS, listOf } from './flow-changes.js'

export default {
  name: 'FlowSteps',
  components: { FlowCard },
  props: { steps: Array, list: { type: String, default: '' }, landing: { type: String, default: '' } },

  // landing: the place under what is dragged, "<list>/<at>"
  setup(props, { expose }) {
    expose({})
    const board = useSide()
    const NAMES = { yes: t('Yes'), no: t('No') }
    // Whether the way into a card, or into one of the answers of a question, was gone and is lit.
    const isGone = (id) => !['', 'waits', 'past'].includes(board.stateOf(id))
    const isAnswer = (step, answer) => board.stateOf(step.id) === answer
    const lands = (at) => props.landing === `${props.list}/${at}`
    const last = computed(() => props.steps.at(-1))
    return { board, NAMES, ANSWERS, listOf, isGone, isAnswer, lands, last, t }
  },
}
</script>

<template>
  <div class="fl-list">
    <template v-for="(step, at) in steps" :key="step.id">
      <div class="fl-spot" :class="{lands: lands(at)}" :data-list="list" :data-at="at"><svg viewBox="0 0 2 24" preserveAspectRatio="none" aria-hidden="true"><path :class="{lit: isGone(step.id)}" d="M1 0V24" /></svg></div>
      <FlowCard :step="step" />
      <div v-if="step.do === 'ask'" class="fl-ways">
        <svg class="fl-fork" viewBox="0 0 100 30" preserveAspectRatio="none" aria-hidden="true"><path :class="{lit: isAnswer(step, 'yes')}" d="M50 0C50 18 25 12 25 30" /><path :class="{lit: isAnswer(step, 'no')}" d="M50 0C50 18 75 12 75 30" /></svg>
        <section v-for="answer in ANSWERS" :key="answer" class="fl-way" :class="[answer, {lit: isAnswer(step, answer)}]" :aria-label="NAMES[answer]">
          <b class="fl-answer">{{ NAMES[answer] }}</b>
          <flow-steps :steps="step[answer]" :list="listOf(step.id, answer)" :landing="landing" />
        </section>
        <svg class="fl-fork" viewBox="0 0 100 30" preserveAspectRatio="none" aria-hidden="true"><path :class="{lit: isAnswer(step, 'yes')}" d="M25 0C25 18 50 12 50 30" /><path :class="{lit: isAnswer(step, 'no')}" d="M75 0C75 18 50 12 50 30" /></svg>
      </div>
    </template>
    <p v-if="!steps.length && list" class="fl-nothing">{{ t('Nothing happens here') }}</p>
    <div v-if="!last || last.do !== 'stop'" class="end fl-spot" :class="{lands: lands(steps.length)}" :data-list="list" :data-at="steps.length"><svg viewBox="0 0 2 24" preserveAspectRatio="none" aria-hidden="true"><path d="M1 0V24" /></svg></div>
  </div>
</template>
