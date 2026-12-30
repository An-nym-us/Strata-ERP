<script>
// When a question of a form is asked: always, or only after an answer to an earlier one. One button says it, and a window
// asks for it; what was chosen there becomes one step that can be undone.
import { computed, reactive, ref } from 'vue'
import { DialogBox, PanelPick, StudioIcon, t } from 'studio-kit'

import { newId } from './blocks.js'
import { answersOf, isStep, nameOfLine, ruleOf, sentenceOf, waysOf, withRule } from './form-rules.js'

export default {
  name: 'QuestionRule',
  components: { DialogBox, PanelPick, StudioIcon },
  props: { label: String, lines: Array, at: Number },
  emits: ['lines'],

  setup(props, { emit, expose }) {
    expose({})
    const isOpen = ref(false)
    const picked = reactive({ other: -1, how: '', what: '' })
    const other = computed(() => props.lines[picked.other])
    const earlier = computed(() => props.lines.slice(0, props.at).flatMap((line, nth) => (isStep(line) ? [] : [[String(nth), nameOfLine(line, nth)]])))
    const others = computed(() => [['-1', t('Nothing: it is always asked')], ...earlier.value])
    const ways = computed(() => (other.value ? waysOf(other.value) : []))
    const answers = computed(() => (other.value ? answersOf(other.value, picked.how) : []))
    const answersToPick = computed(() => answers.value.map((one) => [one, one]))
    // What is picked, or the first there is where that cannot be had any more.
    const settle = () => {
      picked.how = ways.value.some(([how]) => how === picked.how) || !ways.value.length ? picked.how : ways.value[0][0]
      picked.what = answers.value.includes(picked.what) ? picked.what : answers.value[0] || ''
    }
    const pick = (more) => {
      Object.assign(picked, more)
      settle()
    }
    const open = () => {
      const rule = ruleOf(props.lines, props.at)
      pick(rule ? { other: props.lines.indexOf(rule.other), how: rule.how, what: rule.what } : { other: -1, how: '', what: '' })
      isOpen.value = true
    }
    const keep = () => {
      isOpen.value = false
      emit('lines', withRule(props.lines, props.at, picked, newId('q')))
    }
    const rule = computed(() => ruleOf(props.lines, props.at))
    const said = computed(() => sentenceOf(props.lines, props.at) || t('Always'))
    const next = computed(() => sentenceOf(withRule(props.lines, props.at, picked, 'new'), props.at) || t('Always'))
    return { isOpen, picked, other, earlier, others, ways, answers, answersToPick, rule, said, next, pick, open, keep, t }
  },
}
</script>

<template>
  <div class="st-row"><span class="st-label">{{ label }}</span>
    <button type="button" class="st-button ws-rule" :class="{lost: rule && !rule.works}" aria-haspopup="dialog" :aria-label="`${label}: ${said}`" @click="open"><StudioIcon name="question" /><span>{{ said }}</span></button></div>
  <DialogBox v-if="isOpen" :title="t('When is it asked?')" middle @close="isOpen = false">
    <div class="ws-asking">
      <PanelPick listed :label="t('It waits for the answer to')" :choices="others" :model-value="String(picked.other)" @update:model-value="pick({other: Number($event)})" />
      <PanelPick v-if="other" listed :label="t('It is asked when')" :choices="ways" :model-value="picked.how" @update:model-value="pick({how: $event})" />
      <PanelPick v-if="answers.length" listed :label="t('Which answer')" :choices="answersToPick" :model-value="picked.what" @update:model-value="pick({what: $event})" />
      <p class="st-hint" role="status">{{ next }}</p>
      <p v-if="other" class="st-hint">{{ t('A question that is not asked need not be answered, and nothing is kept of it.') }}</p>
    </div>
    <template #foot><button type="button" class="btn" @click="isOpen = false">{{ t('Cancel') }}</button><button type="button" class="btn primary" @click="keep">{{ t('Done') }}</button></template>
  </DialogBox>
</template>
