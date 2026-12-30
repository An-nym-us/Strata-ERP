<script>
// A line of text to type in the panel; `value` with every letter, so the page follows what is typed; `most`: letters it
// may have, 0 for any number. `typed` is said once what was typed is done with.
export default {
  name: 'PanelText',
  props: { label: String, modelValue: String, placeholder: { type: String, default: '' }, hint: { type: String, default: '' }, long: Boolean, most: { type: Number, default: 0 } },
  emits: ['update:modelValue', 'typed'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <label class="st-row"><span class="st-label">{{ label }}</span>
    <textarea v-if="long" rows="3" :maxlength="most || null" :value="modelValue" :placeholder="placeholder" @input="$emit('update:modelValue', $event.target.value)" @change="$emit('typed')" />
    <input v-else type="text" :maxlength="most || null" :value="modelValue" :placeholder="placeholder" @input="$emit('update:modelValue', $event.target.value)" @change="$emit('typed')">
    <small v-if="hint">{{ hint }}</small></label>
</template>
