<script>
// Every version that was published, the newest first; an older one comes back as a draft, to look at before it is published.
import { computed } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { t } from '@client/shared/texts.js'
import { attempt, notify } from '@client/shared/store.js'
import { formatValue } from '@client/shared/format.js'
import { useSide } from './kit/own-side.js'

export default {
  name: 'HistoryDialog',
  components: { DialogBox },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const { draft } = useSide()
    const parts = computed(() => draft.histories || [{ label: '', draft, bringBack: draft.bringBack }])
    // Nothing is said where nothing was done: another thing was being opened by then.
    const bringBack = (part, number) =>
      attempt(async () => {
        if ((await part.bringBack(number)) !== false) {
          notify(t('Version {0} is your draft now. Publish it to give it to everybody.', number), 'ok')
          emit('close')
        }
      })
    const when = (moment) => formatValue(moment, { type: 'datetime' })
    return { parts, bringBack, when, t }
  },
}
</script>

<template>
  <DialogBox :title="t('History')" @close="$emit('close')">
    <template v-for="part in parts" :key="part.label">
      <h4 v-if="part.label">{{ part.label }}</h4>
      <p v-if="!part.draft.history.length" class="st-hint">{{ t('Nothing was published here yet. What you see is as the app ships it.') }}</p>
      <ol class="st-history">
        <li v-for="one in part.draft.history" :key="one.number" :class="{now: one.number === part.draft.published.number}">
          <b>{{ one.number }}</b><span><strong>{{ one.author }}</strong> {{ when(one.on) }}<small>{{ one.note || t('No note') }}</small></span>
          <em v-if="one.number === part.draft.published.number">{{ t('Shown to everybody') }}</em>
          <button v-else type="button" class="btn" @click="bringBack(part, one.number)">{{ t('Bring it back') }}</button>
        </li>
      </ol>
    </template>
  </DialogBox>
</template>
