<script>
// Looking over what is about to be published, and publishing it.
import { onMounted, ref } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { t } from '@client/shared/texts.js'
import { attempt, notify, sure } from '@client/shared/store.js'
import StudioIcon from './kit/StudioIcon.vue'
import { useSide } from './kit/own-side.js'

export default {
  name: 'PublishDialog',
  components: { DialogBox, StudioIcon },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const note = ref('')
    const busy = ref(false)
    const settled = ref(false) // every change is in the draft, so that the list names all there is
    onMounted(async () => {
      await attempt(() => side.settled && side.settled())
      settled.value = true
    })
    // `work` gives what to say when it is done, or false when it was refused: that is said already, or asked by the frame,
    // under this dialog.
    const run = async (work) => {
      if (busy.value || !settled.value) {
        return
      }
      busy.value = true
      const said = await work().finally(() => (busy.value = false))
      if (said) {
        notify(said, 'ok')
      }
      if (said || side.draft.elsewhere) {
        emit('close')
      }
    }
    const publish = (over) =>
      run(async () => {
        const done = await side.draft.publish(note.value.trim(), over)
        return done !== false && (side.published ? side.published() : t('Published. Everybody sees it now.'))
      })
    const drop = async () => {
      if (await sure(t('Throw the draft away? What you changed since the last time it was published is gone.'), t('Throw it away'), true)) {
        await run(async () => (await side.draft.drop()) !== false && t('The draft is gone. Nothing changed for anybody.'))
      }
    }
    return { side, note, busy, settled, publish, drop, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Review and publish')" :busy="busy" @close="$emit('close')">
    <p v-if="side.draft.overtaken" class="st-warning">{{ t('{0} published a newer version while you were working. Publishing yours puts it in the place of theirs, which stays in the history.', side.draft.history[0] ? side.draft.history[0].author : t('Somebody')) }}</p>
    <ul class="st-changes"><li v-for="sentence in side.sentences()" :key="sentence"><StudioIcon name="tick" />{{ sentence }}</li></ul>
    <label class="st-row"><span class="st-label">{{ t('A note for the history') }}</span><input v-model="note" type="text" maxlength="200" :placeholder="t('What you changed and why')"></label>
    <p class="st-hint">{{ side.whenSeen && side.whenSeen() || t('Everybody sees it as soon as it is published.') }} {{ t('The version before it can be brought back from the history.') }}</p>
    <template #foot>
      <button type="button" class="btn" :disabled="busy || !settled" @click="drop">{{ t('Throw the draft away') }}</button>
      <button type="button" class="btn primary" :disabled="busy || !settled" @click="publish(side.draft.overtaken)">{{ side.draft.overtaken ? t('Publish mine over it') : t('Publish') }}</button>
    </template>
  </DialogBox>
</template>
