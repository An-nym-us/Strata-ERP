<script>
// The Cancel button and the confirm button at the foot of a database dialog, and why the server refused, when it did.
import { inject, ref } from 'vue'

import { t } from '../shared/texts.js'

export default {
  name: 'DialogActions',

  props: {
    form: { type: String, required: true },
    label: { type: String, required: true },
    ready: Boolean,
    danger: Boolean,
  },

  emits: ['cancel'],

  setup(_props, { expose }) {
    expose({})
    return { refused: inject('databaseRefusal', ref('')), t }
  },
}
</script>

<template>
  <p v-if="refused" class="database-problem grow" role="alert">{{ refused }}</p>
  <span v-else class="grow" />
  <button class="btn quiet" type="button" @click="$emit('cancel')">{{ t('Cancel') }}</button>
  <button class="btn" :class="danger ? 'danger' : 'primary'" type="submit" :form="form" :disabled="!ready">{{ label }}</button>
</template>
