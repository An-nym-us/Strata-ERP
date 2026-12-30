<script>
// The window of the bar over words (WordTools.vue) in which their size or their colour is chosen. Each choice looks as the words will.
import { StudioIcon, t } from 'studio-kit'

export const CHOICES = {
  size: [['small', t('Small')], ['', t('As usual')], ['large', t('Large')], ['larger', t('Larger')], ['largest', t('Largest')]],
  colour: [['', t('As the rest')], ['main', t('Main')], ['second', t('Second')], ['spark', t('Bright')]],
}

export default {
  name: 'WordLook',
  components: { StudioIcon },
  // `look`: 'size' or 'colour'; `modelValue`: what the words have; `hint`: what else is to be known.
  props: { look: String, modelValue: { type: String, default: '' }, hint: { type: String, default: '' } },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
    return { CHOICES, t }
  },
}
</script>

<template>
  <div class="ws-word-look" role="group" :aria-label="look === 'size' ? t('Size') : t('Colour')">
    <button v-for="[value, label] in CHOICES[look]" :key="value" type="button" :aria-pressed="String(value === modelValue)" @click="$emit('update:modelValue', value)"><i v-if="look === 'colour'" class="ws-word-colour" :class="`in-${value || 'rest'}`" aria-hidden="true" /><span :class="look === 'size' && value && `words-${value}`">{{ label }}</span><StudioIcon v-if="value === modelValue" name="tick" :size="14" /></button>
    <small v-if="hint">{{ hint }}</small>
  </div>
</template>
