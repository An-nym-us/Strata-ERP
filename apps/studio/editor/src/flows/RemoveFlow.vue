<script>
// Asks before an automation is deleted, for which its name is typed.
import { computed, ref } from 'vue'

import { attempt, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'RemoveFlow',
  directives: { focus },
  components: { DialogBox },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const known = side.title
    const typed = ref('')
    const busy = ref(false)
    // Spaces at its ends are not seen in the name, so they need not be typed.
    const isSure = computed(() => typed.value.trim() === known.trim())
    const go = oneAtATime(async () => {
      if (isSure.value) {
        await attempt(async () => {
          await side.remove(known)
          notify(t('The automation is deleted. What it did stays as it is.'), 'ok')
          emit('close')
        })
      }
    }, busy)
    return { known, typed, busy, isSure, go, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Delete the automation?')" question middle :busy="busy" @close="$emit('close')">
    <p>{{ t('It stops at once, and goes with all its versions. It cannot be brought back.') }}</p>
    <label class="st-row"><span class="st-label">{{ t('Type the name of the automation to delete it') }}</span><input v-model="typed" type="text" autocomplete="off" :placeholder="known"></label>
    <template #foot>
      <button type="button" class="btn danger" :disabled="busy || !isSure" @click="go">{{ t('Delete it') }}</button>
      <button v-focus type="button" class="btn primary" :disabled="busy" @click="$emit('close')">{{ t('Keep it') }}</button>
    </template>
  </DialogBox>
</template>
