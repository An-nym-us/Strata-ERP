<script>
// A choice with all its possibilities in sight, one under the other: <field name="..." widget="radio"/>.
import { useId } from 'vue'

export default {
  name: 'RadioChoice',
  props: { choices: Array, modelValue: String, label: String },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
    return { group: useId() }
  },
}
</script>

<template>
  <div class="radio-choice" role="radiogroup" :aria-label="label">
    <label v-for="choice in choices" :key="choice.value"><input type="radio" :name="group" :value="choice.value" :checked="choice.value === modelValue" @change="$emit('update:modelValue', choice.value)">{{ choice.label }}</label>
  </div>
</template>
