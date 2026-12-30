<script>
// Asks what a new document is called, and makes it. Nobody else sees it before it is published.
import { ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'NewDocument',
  directives: { focus },
  components: { DialogBox },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const name = ref('')
    const busy = ref(false)
    const go = oneAtATime(async () => {
      if (name.value.trim()) {
        await attempt(async () => {
          await side.documents.make(name.value.trim())
          emit('close')
        })
      }
    }, busy)
    return { name, busy, go, t }
  },
}
</script>

<template>
  <DialogBox :title="t('A new document to print')" :busy="busy" @close="$emit('close')">
    <label class="st-row"><span class="st-label">{{ t('What it is called in the Print menu') }}</span><input v-model="name" v-focus type="text" maxlength="80" :placeholder="t('Delivery note')" @keydown.enter="go"></label>
    <p class="st-hint">{{ t('It begins with its title alone. You put the rest on it, and people can print it once you publish it.') }}</p>
    <template #foot>
      <button type="button" class="btn" :disabled="busy" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="busy || !name.trim()" @click="go">{{ t('Make it') }}</button>
    </template>
  </DialogBox>
</template>
