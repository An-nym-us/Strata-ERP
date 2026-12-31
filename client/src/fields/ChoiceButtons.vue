<script>
// A choice drawn as buttons beside each other, of which one is pressed: <field name="..." widget="selection_badge"/>.
import { computed, useTemplateRef } from 'vue'

export default {
  name: 'ChoiceButtons',
  props: { choices: Array, modelValue: [String, Number], label: String, required: Boolean, disabled: Boolean },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({ box: useTemplateRef('box') }) // the element the choices are in
    // The one button the Tab key comes to: the pressed one, or the first while none is.
    const tabStop = computed(() => Math.max(0, props.choices.findIndex((choice) => choice.value === props.modelValue)))
    // A press on the pressed one empties the field, where it may be empty.
    const press = (value) => {
      if (value !== props.modelValue) {
        emit('update:modelValue', value)
      } else if (!props.required) {
        emit('update:modelValue', null)
      }
    }
    // The arrow keys choose the next one or the one before, round and round, as they do among a browser's own radio marks; Home and
    // End the first and the last. Where people read from right to left the next one stands on the left. With Alt, Ctrl or the like
    // they are the browser's.
    const walk = (event) => {
      const { currentTarget: group, key } = event
      const count = props.choices.length
      const at = [...group.children].indexOf(event.target)
      const right = getComputedStyle(group).direction === 'rtl' ? -1 : 1
      const to = { ArrowDown: at + 1, ArrowUp: at - 1, ArrowRight: at + right, ArrowLeft: at - right, Home: 0, End: count - 1 }[key]
      if (to === undefined || event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) {
        return
      }
      event.preventDefault()
      const place = (to + count) % count
      group.children[place].focus()
      if (props.choices[place].value !== props.modelValue) {
        emit('update:modelValue', props.choices[place].value)
      }
    }
    return { tabStop, press, walk }
  },
}
</script>

<template>
  <div ref="box" class="choice-buttons" role="radiogroup" :aria-label="label" @keydown="walk">
    <button v-for="(choice, at) in choices" :key="choice.value" class="chip" :class="{on: choice.value === modelValue}" type="button" role="radio" :value="choice.value" :aria-checked="choice.value === modelValue" :tabindex="at === tabStop ? 0 : -1" :disabled="disabled" @click="press(choice.value)">{{ choice.label }}</button>
  </div>
</template>
