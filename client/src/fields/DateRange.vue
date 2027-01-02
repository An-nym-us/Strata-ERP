<script>
// A stretch of time typed in on one line, its start and its end each a field of the record: <field name="..." widget="daterange"
// options="{'end_date_field': '...'}"/>. Where the person does not have the other field, this one stands alone. It is read in
// FieldValue.vue.
import { computed, inject, nextTick, ref, useTemplateRef, watch } from 'vue'

import { t } from '../shared/texts.js'
import { dateOptions, dayText, otherDateOf } from './date-options.js'
import DateField from './DateField.vue'

export default {
  name: 'DateRange',
  components: { DateField },
  props: { node: Object, field: Object },

  setup(props, { expose }) {
    expose({})
    const form = inject('form')
    const attrs = computed(() => props.node.attrs)
    const alwaysRange = computed(() => dateOptions(attrs.value).alwaysRange)
    const own = computed(() => ({ field: props.field, attrs: attrs.value, value: form.values[props.field.name] }))
    // The other end, or null. It is held to the same options, but that the two are in order is told once, under this one.
    const other = computed(() => {
      const found = otherDateOf(attrs.value)
      const field = found && form.fields[found.name]
      return field && field.type === props.field.type ? { field, attrs: { ...attrs.value, name: field.name, widget: '' }, value: form.values[field.name], isStart: found.isStart } : null
    })
    const inOrder = (one) => (other.value.isStart ? [other.value, one] : [one, other.value])

    // The other end has its box once it holds something or was asked for, and keeps it while the person is there, emptied or not.
    const isOpen = ref(false)
    watch(() => Boolean(alwaysRange.value || (other.value && other.value.value)), (isNeeded) => (isOpen.value ||= isNeeded), { immediate: true })
    const sides = computed(() => (other.value && isOpen.value ? inOrder(own.value) : [own.value]))
    const mayAdd = computed(() => Boolean(other.value) && !isOpen.value && !other.value.field.readonly)
    const place = useTemplateRef('place')
    const addOther = async () => {
      isOpen.value = true
      await nextTick()
      place.value?.querySelector(`[data-end="${other.value.field.name}"] :is(input, select)`)?.focus()
    }
    const set = (name, value) => {
      form.setValue(name, value)
      form.commit(name)
    }

    const textOf = (side) => dayText(side.value, side.field, side.attrs)
    return { form, own, other, sides, mayAdd, addOther, set, textOf, t }
  },
}
</script>

<template>
  <DateField v-if="!other" :field="field" :attrs="own.attrs" :model-value="own.value" :values="form.values" :label="field.label" @update:model-value="set(field.name, $event)" />
  <span v-else ref="place" class="date-range">
    <template v-for="(side, at) in sides" :key="side.field.name">
      <span v-if="at" class="date-arrow" aria-hidden="true">→</span>
      <span v-if="side.field.readonly && side.field !== field" class="f-read"><span class="sr">{{ side.field.label }}</span> {{ textOf(side) }}</span>
      <DateField v-else :data-end="side.field.name" :field="side.field" :attrs="side.attrs" :model-value="side.value" :values="form.values" :label="side.field.label" @update:model-value="set(side.field.name, $event)" />
    </template>
    <button v-if="mayAdd" class="btn link" type="button" @click="addOther">{{ other.isStart ? t('Add a start') : t('Add an end') }}</button>
  </span>
</template>
