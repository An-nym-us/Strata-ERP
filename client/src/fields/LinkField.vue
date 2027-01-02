<script>
// A box for an address of the web, an email address or a telephone number, with a small link beside it that opens what is
// typed, as soon as that can be opened (addresses.js).
import { computed } from 'vue'

import { linkTo } from '../shared/addresses.js'
import { t } from '../shared/texts.js'
import ValueLink from './ValueLink.vue'

// Of each kind: the keys a phone shows for it, what its link does, and the sign of that.
const KINDS = {
  url: { keys: 'url', does: 'Open the address', sign: 'M7 3.500H3V13h9.500V9M9.500 2.500h4v4M13.500 2.500l-6 6' },
  email: { keys: 'email', does: 'Write an email', sign: 'M2 4h12v8.500H2zM2 4.500L8 9l6-4.500' },
  phone: { keys: 'tel', does: 'Call', sign: 'M5 1.800h6v12.400H5zM7.200 12h1.600' },
}

export default {
  name: 'LinkField',
  components: { ValueLink },
  props: { kind: String, modelValue: String, label: String, placeholder: String, size: Number },
  emits: ['update:modelValue', 'done'],

  setup(props, { expose }) {
    expose({})
    const about = computed(() => KINDS[props.kind])
    const opens = computed(() => linkTo(props.kind, props.modelValue) !== '')
    return { about, opens, t }
  },
}
</script>

<template>
  <span class="link-field">
    <input
      type="text" class="f-input" :inputmode="about.keys" autocomplete="off" autocapitalize="off" spellcheck="false" :value="modelValue ?? ''" :placeholder="placeholder" :maxlength="size || null" :aria-label="label"
      @input="$emit('update:modelValue', $event.target.value || null)" @change="$emit('done')"
    >
    <ValueLink v-if="opens" class="link-field-open" :kind="kind" :value="modelValue" :title="t(about.does)" :aria-label="t(about.does)"><svg viewBox="0 0 16 16" aria-hidden="true"><path :d="about.sign" /></svg></ValueLink>
  </span>
</template>
