<script>
// A field that links to one record of any of several kinds: which kind, and then the record.
import { computed, ref, watch } from 'vue'
import { t } from '../shared/texts.js'
import Many2oneField from './Many2oneField.vue'

export default {
  name: 'ReferenceField',
  components: { Many2oneField },
  props: { field: Object, modelValue: Object, readonly: Boolean, required: Boolean, placeholder: String, link: Object }, // link: as Many2oneField's
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const choices = computed(() => props.field.selection || [])
    const kind = ref('') // the kind picked, also while no record is
    watch(() => props.modelValue, (value) => {
      if (value || choices.value.length === 1) {
        kind.value = value ? value.model : choices.value[0].value
      }
    }, { immediate: true })
    // The server names the kinds one may link to; a link to another kind is shown by its name and can be replaced.
    const known = computed(() => choices.value.some((choice) => choice.value === kind.value))
    const linked = computed(() => ({ type: 'many2one', model: kind.value, open: known.value }))
    const pickKind = (model) => {
      kind.value = model
      if (props.modelValue && props.modelValue.model !== model) {
        emit('update:modelValue', null)
      }
    }
    const pick = (value) => emit('update:modelValue', value && { model: kind.value, id: value.id, name: value.name })
    return { choices, kind, known, linked, pickKind, pick, t }
  },
}
</script>

<template>
  <Many2oneField v-if="readonly && known" :field="linked" :link="link" :model-value="modelValue" readonly />
  <span v-else-if="readonly" class="f-read">{{ modelValue ? modelValue.name : '' }}</span>
  <div v-else class="reference">
    <select v-if="choices.length !== 1 || !known" class="f-input" :value="known ? kind : ''" :aria-label="t('Kind of record')" @change="pickKind($event.target.value)">
      <option v-if="!known || !required" value="" />
      <option v-for="choice in choices" :key="choice.value" :value="choice.value">{{ choice.label }}</option>
    </select>
    <Many2oneField v-if="known" :key="kind" :field="linked" :link="link" :model-value="modelValue" :required="required" :placeholder="placeholder" @update:model-value="pick" />
    <span v-else-if="modelValue" class="f-read">{{ modelValue.name }}</span>
  </div>
</template>
