<script>
// Something that is on or off. `disabled`: it cannot be turned here, and the hint says why.
export default {
  name: 'PanelSwitch',
  props: { label: String, modelValue: Boolean, hint: { type: String, default: '' }, disabled: Boolean },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <label class="st-switch"><span>{{ label }}<small v-if="hint">{{ hint }}</small></span>
    <input type="checkbox" :checked="modelValue" :disabled="disabled" @change="$emit('update:modelValue', $event.target.checked)"><i /></label>
</template>
