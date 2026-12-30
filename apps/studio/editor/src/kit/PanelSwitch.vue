<script>
// Something that is on or off.
export default {
  name: 'PanelSwitch',
  props: { label: String, modelValue: Boolean, hint: { type: String, default: '' } },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <label class="st-switch"><span>{{ label }}<small v-if="hint">{{ hint }}</small></span>
    <input type="checkbox" :checked="modelValue" @change="$emit('update:modelValue', $event.target.checked)"><i /></label>
</template>
