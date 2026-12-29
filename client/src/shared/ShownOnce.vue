<script>
// Something the server says one time only (a new API key, a password it made up): the text,
// a button that copies it, and a line saying it will not be shown again.
import { ref } from 'vue'
import { t } from './texts.js'

export default {
  name: 'ShownOnce',
  props: { text: String, hint: String },

  setup(props, { expose }) {
    expose({})
    const copied = ref(false)
    const copy = async () => {
      try {
        await navigator.clipboard.writeText(props.text)
        copied.value = true
        setTimeout(() => (copied.value = false), 1600)
      } catch {
        // no clipboard here (an old browser, a page not served safely): the text stays selectable
      }
    }
    return { copied, copy, t }
  },
}
</script>

<template>
  <div class="once" role="status">
    <p class="once-hint">{{ hint }}</p>
    <div class="once-row">
      <code class="once-text">{{ text }}</code>
      <button class="btn" type="button" @click="copy">{{ t('Copy') }}</button>
      <span v-if="copied" class="saved-tick">✓ {{ t('Copied') }}</span>
    </div>
  </div>
</template>
