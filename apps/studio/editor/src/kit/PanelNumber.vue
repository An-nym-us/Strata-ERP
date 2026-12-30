<script>
// A whole number to type in the panel, or with `slides` to choose between the two ends of a line.
export default {
  name: 'PanelNumber',
  props: { label: String, modelValue: Number, least: { type: Number, default: 0 }, most: Number, slides: Boolean, unit: { type: String, default: '' } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const take = (event) => {
      const said = Math.round(Number(event.target.value))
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
    <input :type="slides ? 'range' : 'number'" :min="least" :max="most" step="1" :value="modelValue" @input="take"></label>
</template>
