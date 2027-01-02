<script>
// A number to type in the panel, or with `slides` to choose between the two ends of a line: a whole one, or with the `step` 0.1 one with
// a digit after the point.
export default {
  name: 'PanelNumber',
  props: { label: String, modelValue: Number, least: { type: Number, default: 0 }, most: Number, slides: Boolean, unit: { type: String, default: '' }, step: { type: Number, default: 1 } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const take = (event) => {
      const digits = props.step < 1 ? 10 : 1
      const said = Math.round(Number(event.target.value) * digits) / digits
      if (event.target.value !== '' && said >= props.least && said <= props.most) {
        emit('update:modelValue', said)
      }
    }
    return { take }
  },
}
</script>

<template>
  <label class="st-row"><span class="st-label">{{ label }}<output v-if="slides">{{ modelValue }}{{ unit }}</output></span>
    <input :type="slides ? 'range' : 'number'" :min="least" :max="most" :step="step" :value="modelValue" @input="take"></label>
</template>
