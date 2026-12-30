<script>
// Asks before an app made here is taken away for good: what goes, what stays, and its name, typed. The server asks for the name too.
import { computed, ref } from 'vue'

import { attempt, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'TakeAway',
  directives: { focus },
  components: { DialogBox, StudioIcon },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const known = side.nameKnown()
    const typed = ref('')
    const busy = ref(false)
    const isSure = computed(() => typed.value.trim() === known.trim()) // spaces at its ends are not seen in the name
    const boards = side.dashboards()
      .map((name) => `"${name}"`)
      .join(', ')
    const lines = [
      { icon: 'menu', words: t('Entries in its menu: {0}', side.draft.content.entries.length) },
      ...(boards ? [{ icon: 'bars', words: t('Dashboards that stand in it: {0}. They stay, and stand by themselves on the home screen from then on.', boards) }] : []),
      { icon: 'clock', words: t('Versions that were published: {0}', side.draft.history.length) },
    ]
    const go = oneAtATime(async () => {
      if (isSure.value) {
        await attempt(async () => {
          await side.takeAway(known)
          notify(t('"{0}" is gone. The screens that were in it are where they were.', known), 'ok')
          emit('close')
        })
      }
    }, busy)
    return { title: t('Take "{0}" away?', known), known, typed, busy, isSure, lines, go, t }
  },
}
</script>

<template>
  <DialogBox :title="title" question middle :busy="busy" @close="$emit('close')">
    <div class="st-asked"><span class="st-asked-picture"><StudioIcon name="trash" :size="30" /></span>
      <p>{{ t('It disappears for everybody, and it cannot be brought back. The screens in it and everything that was written there stay.') }}</p></div>
    <ul class="st-needs"><li v-for="line in lines" :key="line.icon"><span class="st-sign"><StudioIcon :name="line.icon" :size="16" /></span><span>{{ line.words }}</span></li></ul>
    <label class="st-row"><span class="st-label">{{ t('Type the name of the app to take it away') }}</span><input v-model="typed" type="text" autocomplete="off" :placeholder="known"></label>
    <template #foot>
      <button type="button" class="btn danger" :disabled="busy || !isSure" @click="go">{{ t('Take it away') }}</button>
      <button v-focus type="button" class="btn primary" :disabled="busy" @click="$emit('close')">{{ t('Keep it') }}</button>
    </template>
  </DialogBox>
</template>
