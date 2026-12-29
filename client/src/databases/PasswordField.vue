<script>
// One password box in a database dialog: its label, a hidden type and the autocomplete the browser needs.
import { focus } from '../shared/focus.js'

export default {
  name: 'PasswordField',
  directives: { focus },

  props: {
    modelValue: { type: String, default: '' },
    label: { type: String, required: true },
    name: { type: String, required: true },
    autocomplete: { type: String, default: 'current-password' },
    focus: Boolean,
    required: Boolean,
  },

  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
  },
}
</script>

<template>
  <label class="database-field">
    <span>{{ label }}</span>
    <input v-focus="focus" class="f-input" :name="name" :value="modelValue" type="password" :autocomplete="autocomplete" :required="required" @input="$emit('update:modelValue', $event.target.value)">
  </label>
</template>
