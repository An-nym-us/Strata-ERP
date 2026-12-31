<script>
// A choice with all its possibilities in sight, one under the other or beside each other: <field name="..." widget="radio"/>.
import { useId, useTemplateRef } from 'vue'

export default {
  name: 'RadioChoice',
  props: { choices: Array, modelValue: [String, Number], label: String, horizontal: Boolean },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({ box: useTemplateRef('box') }) // the element the choices are in
    return { group: useId() }
  },
}
</script>

<template>
  <div ref="box" class="radio-choice" :class="{beside: horizontal}" role="radiogroup" :aria-label="label">
    <label v-for="choice in choices" :key="choice.value"><input type="radio" :name="group" :value="choice.value" :checked="choice.value === modelValue" @change="$emit('update:modelValue', choice.value)">{{ choice.label }}</label>
  </div>
</template>
