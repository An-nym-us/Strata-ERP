<script>
// Choosing a field of the record or, one step further, of a record it links to: "partner_id.email". `fits(field)`: whether a field
// can be what is wanted; a link is offered as well where something behind it may be.
import { computed, watch } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { useSide } from '../kit/own-side.js'
import { readable } from './flow-fields.js'

export default {
  name: 'FlowField',
  props: { label: String, modelValue: String, fits: { type: Function, default: () => true } },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const board = useSide()
    const first = computed(() => props.modelValue.split('.')[0])
    const link = computed(() => (board.own[first.value]?.type === 'many2one' ? board.own[first.value] : null))
    watch(() => link.value?.model, (model) => model && attempt(() => board.reach(model)), { immediate: true })
    const offered = computed(() => readable(board.own).filter((field) => field.type === 'many2one' || props.fits(field)))
    const below = computed(() => (link.value ? readable(board.fields[link.value.model] || {}).filter(props.fits) : []))
    // The link itself, where that is what is wanted; or else one of its fields has to be chosen.
    const itself = computed(() => (props.fits(link.value) ? t('The name itself') : t('Choose what of it')))
    const isOpen = computed(() => Boolean(link.value) && !props.fits(link.value) && !props.modelValue.includes('.'))
    const take = (path) => emit('update:modelValue', path)
    return { first, link, offered, below, itself, isOpen, take, t }
  },
}
</script>

<template>
  <div class="st-row"><span v-if="label" class="st-label">{{ label }}</span>
    <select :value="first" :aria-label="label || t('Field')" @change="take($event.target.value)"><option value="" disabled>{{ t('Choose a field') }}</option><option v-for="field in offered" :key="field.name" :value="field.name">{{ field.label }}</option></select>
    <select v-if="link && below.length" class="fl-below" :class="{missing: isOpen}" :value="modelValue" :aria-label="t('What of it')" @change="take($event.target.value)"><option :value="first">{{ itself }}</option><option v-for="field in below" :key="field.name" :value="`${first}.${field.name}`">{{ field.label }}</option></select>
  </div>
</template>
