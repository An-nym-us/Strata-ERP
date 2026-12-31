<script>
// Links to several records as boxes to tick, one for each that may be chosen: <field name="..." widget="many2many_checkboxes"/>.
// Where they are too many to be all in sight it draws what is put inside it: the usual tags.
import { computed, useTemplateRef } from 'vue'

import { nameOf, rememberName } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { useFewChoices, useHeld, useKeptFocus, withHeld } from './few-choices.js'

export default {
  name: 'Many2manyCheckboxes',
  // modelValue: the ids of the records held; within: gives the conditions of the view
  props: { field: Object, modelValue: { type: Array, default: () => [] }, label: String, within: { type: Function, default: () => [] } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const found = useFewChoices(() => props.field.model, () => props.within())
    const drawn = useTemplateRef('drawn')
    useKeptFocus(found, () => drawn.value)
    const held = computed(() => props.modelValue || [])
    const seen = useHeld(found, () => held.value)
    const choices = computed(() => withHeld(found.choices, seen.value, (id) => nameOf(props.field.model, id)))
    // What is ticked comes after the ones held, which keep their order.
    const tick = ({ value: id, label: name }) => {
      if (held.value.includes(id)) {
        emit('update:modelValue', held.value.filter((other) => other !== id))
        return
      }
      rememberName(props.field.model, id, name)
      emit('update:modelValue', [...held.value, id])
    }
    return { found, held, choices, tick, t }
  },
}
</script>

<template>
  <slot v-if="found.tooMany" />
  <span v-else-if="!found.ready" class="choices-wait" role="status" aria-busy="true" :aria-label="label" />
  <span v-else-if="!choices.length" class="f-read muted">{{ t('No records match.') }}</span>
  <div v-else ref="drawn" class="radio-choice" role="group" :aria-label="label">
    <label v-for="choice in choices" :key="choice.value"><input type="checkbox" :value="choice.value" :checked="held.includes(choice.value)" @change="tick(choice)">{{ choice.label }}</label>
  </div>
</template>
