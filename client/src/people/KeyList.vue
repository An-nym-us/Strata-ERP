<script>
// API keys as lines: the name, when it was made, until when it works, and a button that takes
// it away. Never the keys themselves: the server keeps only what checks them.
import { formatValue } from '../shared/format.js'
import { staggerOf } from '../shared/motion.js'
import { t } from '../shared/texts.js'

export default {
  name: 'KeyList',
  props: { keys: Array },
  emits: ['revoke'],

  setup(_props, { expose }) {
    expose({})
    const day = (text) => formatValue(text, { type: 'datetime' }, 'day')
    return { day, staggerOf, t }
  },
}
</script>

<template>
  <p v-if="!keys.length" class="muted">{{ t('No API keys.') }}</p>
  <ul v-else class="keys">
    <li v-for="(key, at) in keys" :key="key.id" class="keys-row" :style="{'--i': staggerOf(at)}">
      <span class="keys-name">{{ key.name }}</span>
      <span class="muted">{{ t('made {0}', day(key.create_date)) }}{{ key.expiration_date ? `, ${t('works until {0}', day(key.expiration_date))}` : `, ${t('no end date')}` }}</span>
      <button class="btn danger quiet" type="button" @click="$emit('revoke', key)">{{ t('Revoke') }}</button>
    </li>
  </ul>
</template>
