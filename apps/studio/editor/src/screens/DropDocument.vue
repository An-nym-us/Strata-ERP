<script>
// Asks before a document made in Studio is deleted for good: what goes with it, and what stays.
import { ref } from 'vue'

import { attempt, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'DropDocument',
  directives: { focus },
  components: { DialogBox, StudioIcon },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const { name } = side.documents.current
    const busy = ref(false)
    const go = oneAtATime(() =>
      attempt(async () => {
        await side.documents.drop()
        notify(t('"{0}" is gone.', name), 'ok')
        emit('close')
      }), busy)
    return { title: t('Delete "{0}"?', name), busy, go, t }
  },
}
</script>

<template>
  <DialogBox :title="title" question middle :busy="busy" @close="$emit('close')">
    <div class="st-asked"><span class="st-asked-picture"><StudioIcon name="trash" :size="30" /></span>
      <p>{{ t('Nobody can print it any more, and it cannot be brought back: its history goes with it. What was printed with it stays.') }}</p></div>
    <template #foot>
      <button type="button" class="btn danger" :disabled="busy" @click="go">{{ t('Delete it') }}</button>
      <button v-focus type="button" class="btn primary" :disabled="busy" @click="$emit('close')">{{ t('Keep it') }}</button>
    </template>
  </DialogBox>
</template>
