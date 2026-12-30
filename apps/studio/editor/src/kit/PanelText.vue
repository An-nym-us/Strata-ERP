<script>
// A line of text to type in the panel; `value` with every letter, so the page follows what is typed.
export default {
  name: 'PanelText',
  props: { label: String, modelValue: String, placeholder: { type: String, default: '' }, hint: { type: String, default: '' }, long: Boolean },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <label class="st-row"><span class="st-label">{{ label }}</span>
    <textarea v-if="long" rows="3" :value="modelValue" :placeholder="placeholder" @input="$emit('update:modelValue', $event.target.value)" />
    <input v-else type="text" :value="modelValue" :placeholder="placeholder" @input="$emit('update:modelValue', $event.target.value)">
    <small v-if="hint">{{ hint }}</small></label>
</template>
