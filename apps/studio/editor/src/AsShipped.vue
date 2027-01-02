<script>
// Asks before all that was arranged on a thing is taken off the draft: how much that is, who sees more then, and what is gone.
import { ref } from 'vue'

import { attempt, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import TakenOff from './TakenOff.vue'
import { takenOff } from './as-shipped.js'
import { useSide } from './kit/own-side.js'

export default {
  name: 'AsShipped',
  directives: { focus },
  components: { DialogBox, TakenOff },
  emits: ['close', 'done'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const told = takenOff(side, side.draft.content)
    const busy = ref(false)
    const go = oneAtATime(() =>
      attempt(async () => {
        await (side.settled && side.settled()) // a change on its way would come after this one
        if ((await side.draft.putAllBack()) !== false) { // else another thing was opened by then
          notify(t('It is as the app ships it in your draft now. Publish it to give it to everybody.'), 'ok')
        }
        emit('done')
      }), busy)
    return { told, busy, go, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Bring this screen back as the app ships it?')" question middle :busy="busy" @close="$emit('close')">
    <p>{{ t('All {0} changes made here are taken off your draft. Nobody notices before you publish. What is published now stays in the history.', told.count) }}</p>
    <TakenOff :told="told" />
    <template #foot>
      <button type="button" class="btn" :disabled="busy" @click="go">{{ t('Bring it back') }}</button>
      <button v-focus type="button" class="btn primary" :disabled="busy" @click="$emit('close')">{{ t('Keep it as it is') }}</button>
    </template>
  </DialogBox>
</template>
