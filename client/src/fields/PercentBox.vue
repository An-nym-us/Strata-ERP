<script>
// A share typed in as a percentage: <field name="..." widget="percentage"/>. The record keeps 0.5 and the box says "50 %".
import { computed } from 'vue'

import { percentFrom, percentText } from './shares.js'

export default {
  name: 'PercentBox',
  // digits: how many decimals the record keeps of the share; whole: it keeps none, so only 100 %, 200 % and so on can be typed
  props: { modelValue: Number, digits: Number, whole: Boolean, label: String, placeholder: String },
  emits: ['update:modelValue', 'done'],

  setup(props, { emit, expose }) {
    expose({})
    const text = computed(() => percentText(props.modelValue, props.digits))
    // What is typed and is no share the record can keep leaves it as it was.
    const typed = (event) => {
      const share = percentFrom(event.target.value)
      if (share === undefined || (props.whole && !Number.isInteger(share ?? 0))) {
        event.target.value = text.value
        return
      }
      event.target.value = percentText(share, props.digits)
      emit('update:modelValue', share)
      emit('done')
    }
    return { text, typed }
  },
}
</script>

<template>
  <input class="f-input num" type="text" inputmode="decimal" autocomplete="off" :value="text" :aria-label="label" :placeholder="placeholder" @change="typed">
</template>
