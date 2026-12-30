<script>
// The looks a company's printed documents can have, each drawn as a small page in the company's colours: one is chosen by a
// click. What each look colours, frames and fills is as src/documents/Looks.cpp draws it.
import { computed, inject } from 'vue'

const COLOR = /^#[0-9a-f]{6}$/iu

export default {
  name: 'DocumentLook',
  props: { field: Object, modelValue: String, readonly: Boolean },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
    const form = inject('form')
    const colour = (name, otherwise) => computed(() => (COLOR.test(form.values[name] || '') ? form.values[name] : otherwise))
    return { form, primary: colour('primary_color', '#1f4e79'), secondary: colour('secondary_color', '#6b788c') }
  },
}
</script>

<template>
  <div class="looks" role="radiogroup" :aria-label="field.label">
    <button v-for="one in field.selection" :key="one.value" class="look" :class="{on: one.value === modelValue}" type="button" role="radio" :aria-checked="one.value === modelValue" :disabled="readonly" @click="$emit('update:modelValue', one.value)">
      <svg viewBox="0 0 120 156" aria-hidden="true">
        <rect width="120" height="156" fill="#fff" />
        <rect v-if="one.value === 'bold'" width="120" height="26" :fill="primary" />
        <text x="10" y="17" font-size="8" font-weight="700" :font-family="form.values.font === 'serif' ? 'Georgia, serif' : 'sans-serif'" :fill="one.value === 'bold' ? '#fff' : primary">{{ (form.values.name || '').slice(0, 14) }}</text>
        <g :fill="one.value === 'bold' ? '#fff' : '#9aa1ab'"><rect x="84" y="9" width="26" height="2" /><rect x="90" y="13" width="20" height="2" /><rect x="87" y="17" width="23" height="2" /></g>
        <rect v-if="one.value !== 'bold'" x="10" y="25" width="100" :height="one.value === 'striped' ? 1.6 : 0.7" :fill="one.value === 'striped' ? primary : secondary" />
        <rect v-if="one.value === 'boxed'" x="66" y="31" width="44" height="17" fill="none" :stroke="secondary" stroke-width="0.6" />
        <g fill="#59616c"><rect x="69" y="34" width="24" height="2.200" /><rect x="69" y="39" width="30" height="1.800" /><rect x="69" y="43" width="20" height="1.800" /></g>
        <rect x="10" y="54" :width="one.value === 'bold' ? 62 : 50" :height="one.value === 'bold' ? 6 : 4.500" :fill="primary" />
        <rect v-if="one.value === 'boxed' || one.value === 'bold'" x="10" y="68" width="100" height="8" :fill="primary" />
        <rect v-else x="10" y="75" width="100" height="1" :fill="primary" />
        <g :fill="one.value === 'boxed' || one.value === 'bold' ? '#fff' : primary"><rect x="13" y="71" width="22" height="2" /><rect x="93" y="71" width="14" height="2" /></g>
        <g v-for="row in 5" :key="row">
          <rect v-if="one.value === 'striped' && row % 2 === 0" x="10" :y="69 + row * 8" width="100" height="8" :fill="secondary" opacity="0.14" />
          <rect v-if="one.value === 'boxed'" x="10" :y="69 + row * 8" width="100" height="8" fill="none" :stroke="secondary" stroke-width="0.5" />
          <rect v-if="one.value === 'light' || one.value === 'bold'" x="10" :y="77 + row * 8" width="100" height="0.500" :fill="secondary" opacity="0.5" />
          <rect x="13" :y="72 + row * 8" :width="[46, 60, 38, 52, 44][row - 1]" height="2" fill="#59616c" /><rect x="95" :y="72 + row * 8" width="12" height="2" fill="#59616c" />
        </g>
        <rect v-if="one.value === 'bold'" x="66" y="124" width="44" height="8" :fill="primary" />
        <rect v-else x="66" y="124" width="44" height="0.900" :fill="primary" />
        <g :fill="one.value === 'bold' ? '#fff' : primary"><rect x="69" y="127" width="12" height="2.400" /><rect x="92" y="127" width="15" height="2.400" /></g>
        <rect x="10" y="146" width="100" height="0.500" :fill="secondary" opacity="0.5" /><rect x="10" y="149" width="34" height="1.600" fill="#9aa1ab" />
      </svg>
      <span>{{ one.label }}</span>
    </button>
  </div>
</template>
