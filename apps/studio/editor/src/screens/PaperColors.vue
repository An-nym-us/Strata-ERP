<script>
// A colour for words, a line or what is behind them: the few there are, as spots to press, and the usual one.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import { calledColor, colors, grounds } from './paperlooks.js'

export default {
  name: 'PaperColors',
  props: { label: String, modelValue: { type: String, default: '' }, behind: Boolean }, // behind: pale ones, to stand behind words
  emits: ['update:modelValue'],

  setup(props, { expose }) {
    expose({})
    const choices = computed(() => (props.behind ? grounds() : colors()))
    const usual = computed(() => (props.behind ? t('none') : t('the usual one')))
    return { choices, usual, calledColor, t }
  },
}
</script>

<template>
  <div class="st-row"><span class="st-label">{{ label }}</span>
    <div class="st-colors" role="group" :aria-label="label">
      <button type="button" class="none st-color" :class="{on: !modelValue}" :aria-pressed="!modelValue" :title="usual" :aria-label="usual" @mousedown.prevent @click="$emit('update:modelValue', '')" />
      <button v-for="[value, words] in choices" :key="value" type="button" class="st-color" :class="{on: value === modelValue}" :style="{background: value}" :aria-pressed="value === modelValue" :title="words" :aria-label="words" @mousedown.prevent @click="$emit('update:modelValue', value)" />
    </div>
    <small v-if="modelValue">{{ calledColor(modelValue) }}</small></div>
</template>
