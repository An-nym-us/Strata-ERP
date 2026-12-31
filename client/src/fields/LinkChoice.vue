<script>
// A link to another record chosen from all there are, as marks (widget="radio") or as buttons (widget="selection_badge"). Where
// they are too many to be all in sight it draws what is put inside it: the usual box.
import { computed, useTemplateRef } from 'vue'

import { nameOf, rememberName } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { useFewChoices, useHeld, useKeptFocus, withHeld } from './few-choices.js'
import ChoiceButtons from './ChoiceButtons.vue'
import RadioChoice from './RadioChoice.vue'

export default {
  name: 'LinkChoice',
  components: { ChoiceButtons, RadioChoice },
  // look: 'radio' or 'selection_badge'; within: gives the conditions of the view
  props: { field: Object, modelValue: [Object, Number], look: String, horizontal: Boolean, required: Boolean, label: String, within: { type: Function, default: () => [] } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const found = useFewChoices(() => props.field.model, () => props.within())
    const drawn = useTemplateRef('drawn')
    useKeptFocus(found, () => drawn.value?.box)
    const here = computed(() => (props.modelValue && typeof props.modelValue === 'object' ? props.modelValue.id : props.modelValue))
    const seen = useHeld(found, () => (here.value ? [here.value] : []))
    const nameFor = (id) => (id === here.value && props.modelValue.name) || nameOf(props.field.model, id)
    const choices = computed(() => withHeld(found.choices, seen.value, nameFor))
    const choose = (id) => {
      if (here.value) {
        rememberName(props.field.model, here.value, nameFor(here.value)) // it stays a choice, also one that is not among those read
      }
      if (id === null) {
        emit('update:modelValue', null)
        return
      }
      const { label: name } = choices.value.find((choice) => choice.value === id)
      rememberName(props.field.model, id, name)
      emit('update:modelValue', { id, name })
    }
    return { found, here, choices, choose, t }
  },
}
</script>

<template>
  <slot v-if="found.tooMany" />
  <span v-else-if="!found.ready" class="choices-wait" role="status" aria-busy="true" :aria-label="label" />
  <span v-else-if="!choices.length" class="f-read muted">{{ t('No records match.') }}</span>
  <ChoiceButtons v-else-if="look === 'selection_badge'" ref="drawn" :choices="choices" :model-value="here" :label="label" :required="required" @update:model-value="choose" />
  <RadioChoice v-else ref="drawn" :choices="choices" :model-value="here" :label="label" :horizontal="horizontal" @update:model-value="choose" />
</template>
