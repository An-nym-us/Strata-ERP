<script>
// Yes or no as a switch: <field name="..." widget="boolean_toggle"/>. It is pressed where it stands, also in a row or on a card,
// which a press on it does not open, nor does Enter on it leave a row that is typed in.
export default {
  name: 'SwitchButton',
  props: { modelValue: Boolean, disabled: Boolean, label: String },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <button class="switch-button" type="button" role="switch" :aria-checked="Boolean(modelValue)" :aria-label="label" :disabled="disabled" @keydown.enter.stop @click.stop="$emit('update:modelValue', !modelValue)"><i aria-hidden="true" /></button>
</template>
