<script>
// A button that copies a text, and says for a moment that it did: by its sign, and in words to a screen reader. Without a text
// there is nothing to copy, and no button.
import { computed, onBeforeUnmount, ref } from 'vue'

import { notify } from './store.js'
import { t } from './texts.js'

const SAID_FOR = 2000 // milliseconds

export default {
  name: 'CopyButton',
  // what: the name of the field the text is from
  props: { text: String, what: String },

  setup(props, { expose }) {
    expose({})
    const taken = ref(null) // the text copied last, while the button says so
    const copied = computed(() => taken.value === props.text) // another text in its place was not copied
    const name = computed(() => (props.what ? t('Copy {0}', props.what) : t('Copy')))
    let timer = 0
    let onScreen = true
    const say = (text) => {
      clearTimeout(timer)
      taken.value = text
      timer = onScreen ? setTimeout(() => (taken.value = null), SAID_FOR) : 0
    }
    const copy = async () => {
      const { text } = props
      try {
        await navigator.clipboard.writeText(text)
        say(text)
      } catch {
        // an old browser, a page not served safely, or a person who does not allow it
        taken.value = null
        notify(t('The browser did not let this be copied. Select the text and copy it yourself.'))
      }
    }
    onBeforeUnmount(() => {
      onScreen = false
      clearTimeout(timer)
    })
    return { name, copied, copy, t }
  },
}
</script>

<template>
  <span v-if="text" class="copy-button">
    <button class="btn icon" :class="{copied}" type="button" :title="name" :aria-label="name" @click.stop="copy" @keydown.enter.space.stop><svg viewBox="0 0 16 16" aria-hidden="true"><path :d="copied ? 'M3 8.500l3.200 3.200L13 4.800' : 'M5.500 5.500h8v8h-8zM10.500 5.500v-3h-8v8h3'" /></svg></button>
    <span class="sr" role="status">{{ copied ? t('Copied') : '' }}</span>
  </span>
</template>
