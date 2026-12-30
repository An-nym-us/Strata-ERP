<script>
// Making another dashboard out of one: it asks only for the name. `copied` is said with the number of the new one.
import { ref } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { useSide } from '../kit/own-side.js'

const LONGEST = 60 // letters of a name, as the server has it

export default {
  name: 'CopyDashboard',
  directives: { focus },
  components: { DialogBox },
  props: { dashboard: Number, called: String },
  emits: ['close', 'copied'],

  setup(props, { emit, expose }) {
    expose({})
    const side = useSide()
    const busy = ref(false)
    const proposed = () => t('Copy of {0}', props.called.trim() || t('Dashboard without a name')).slice(0, LONGEST).replace(/\p{Surrogate}$/u, '') // no half of a letter that is made of two
    const name = ref(proposed())
    const copy = oneAtATime(async () => {
      if (name.value.trim()) {
        await attempt(async () => emit('copied', await side.copyOf(props.dashboard, name.value.trim())))
      }
    }, busy)
    return { busy, name, copy, LONGEST, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Copy the dashboard')" :busy="busy" @close="$emit('close')">
    <label class="st-row"><span class="st-label">{{ t('What is the copy called?') }}</span><input v-model="name" v-focus type="text" :maxlength="LONGEST" @keydown.enter="copy"></label>
    <p class="st-hint">{{ t('Only you see it until you publish it. It does not change when the other one does.') }}</p>
    <template #foot>
      <button type="button" class="btn" :disabled="busy" @click="$emit('close')">{{ t('Cancel') }}</button>
      <button type="button" class="btn primary" :disabled="busy || !name.trim()" @click="copy">{{ t('Copy it') }}</button>
    </template>
  </DialogBox>
</template>
