<script>
// Choosing one of the website's own signs, or none.
import { t, useSide } from 'studio-kit'

export default {
  name: 'IconChoice',
  props: { label: String, modelValue: String },
  emits: ['update:modelValue'],

  setup(_props, { expose }) {
    expose({})
    return { site: useSide(), t }
  },
}
</script>

<template>
  <div class="st-row"><span class="st-label">{{ label }}</span>
    <div class="ws-icons" role="group" :aria-label="label"><button type="button" :class="{on: !modelValue}" :aria-pressed="!modelValue" :title="t('None')" @click="$emit('update:modelValue', '')">–</button><button v-for="name in site.kit.icons" :key="name" type="button" :class="{on: modelValue === name}" :aria-pressed="modelValue === name" :title="name" @click="$emit('update:modelValue', name)"><i :style="{'--sign': `url(/site/assets/icon/${name}.svg)`}" /></button></div></div>
</template>
