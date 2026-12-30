<script>
// A fixed value of a field: a choice, yes or no, a record, or something typed.
import { computed } from 'vue'

import { nameOf } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import Many2oneField from '@client/fields/Many2oneField.vue'
import { BOXES, inBox, outOfBox } from './flow-fields.js'

export default {
  name: 'FlowFixed',
  components: { Many2oneField },
  props: { field: Object, modelValue: [Boolean, String, Number], label: String, none: { type: String, default: '' } }, // none: the words for no value, where that means something
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const linked = computed(() => (props.modelValue ? { id: props.modelValue, name: nameOf(props.field.model, props.modelValue) } : null))
    const choices = computed(() => (props.field.type === 'boolean' ? [[true, t('Yes')], [false, t('No')]] : (props.field.selection || []).map(({ value, label }) => [value, label])))
    const isChosen = computed(() => ['boolean', 'selection'].includes(props.field.type))
    // A list gives back words, so a choice goes by where it stands; before the first is none at all.
    const at = computed(() => choices.value.findIndex(([value]) => value === props.modelValue))
    const unsaid = computed(() => props.none || (isChosen.value ? t('Choose one') : props.field.type === 'many2one' ? t('Type to find one') : t('Write it here')))
    const choose = (nth) => emit('update:modelValue', choices.value[nth]?.[0] ?? null)
    const take = (typed) => emit('update:modelValue', outOfBox(typed, props.field))
    const found = computed(() => ({ model: props.field.model }))
    return { linked, found, choices, isChosen, at, unsaid, choose, take, typed: computed(() => inBox(props.modelValue, props.field)), BOXES, t }
  },
}
</script>

<template>
  <div class="st-row"><span v-if="label" class="st-label">{{ label }}</span>
    <select v-if="isChosen" :value="at" :aria-label="label || field.label" @change="choose(Number($event.target.value))"><option v-if="none || at < 0" :value="-1">{{ unsaid }}</option><option v-for="([, words], nth) in choices" :key="nth" :value="nth">{{ words }}</option></select>
    <Many2oneField v-else-if="field.type === 'many2one'" :field="found" :model-value="linked" :placeholder="unsaid" @update:model-value="$emit('update:modelValue', $event ? $event.id : null)" />
    <textarea v-else-if="field.type === 'text'" rows="2" maxlength="1000" :value="typed" :aria-label="label || field.label" :placeholder="unsaid" @change="take($event.target.value)" />
    <input v-else :type="BOXES[field.type]" step="any" maxlength="1000" :value="typed" :aria-label="label || field.label" :placeholder="unsaid" @change="take($event.target.value)">
  </div>
</template>
