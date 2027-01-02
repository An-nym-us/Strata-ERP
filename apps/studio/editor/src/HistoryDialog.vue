<script>
// Every version that was published, the newest first; an older one comes back as a draft, to look at before it is published. The last
// line of what an app ships is how that looks without anything arranged on it.
import { computed, ref } from 'vue'

import DialogBox from '@client/shared/DialogBox.vue'
import { t } from '@client/shared/texts.js'
import { attempt, notify } from '@client/shared/store.js'
import { formatValue } from '@client/shared/format.js'
import AsShipped from './AsShipped.vue'
import { takenOff } from './as-shipped.js'
import { useSide } from './kit/own-side.js'

export default {
  name: 'HistoryDialog',
  components: { AsShipped, DialogBox },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const { draft } = side
    attempt(() => side.learnHistory?.())
    const parts = computed(() => (side.drafts || draft).histories || [{ label: '', draft, bringBack: draft.bringBack }])
    // Nothing is said where nothing was done: another thing was being opened by then.
    const bringBack = (part, number) =>
      attempt(async () => {
        if ((await part.bringBack(number)) !== false) {
          notify(t('Version {0} is your draft now. Publish it to give it to everybody.', number), 'ok')
          emit('close')
        }
      })
    const when = (moment) => formatValue(moment, { type: 'datetime' })
    const isAsking = ref(false) // whether all is to be taken off
    const isArranged = computed(() => Boolean(draft.shipped) && takenOff(side, draft.content).count > 0)
    const beginning = computed(() => (side.documents?.current?.own ? t('As it was made') : t('As the app ships it')))
    return { parts, bringBack, when, isAsking, isArranged, beginning, t }
  },
}
</script>

<template>
  <DialogBox :title="t('History')" @close="$emit('close')">
    <template v-for="part in parts" :key="part.label">
      <h4 v-if="part.label">{{ part.label }}</h4>
      <p v-if="!part.draft.history.length && !part.draft.shipped" class="st-hint">{{ t('Nothing was published here yet. What you see is as the app ships it.') }}</p>
      <ol class="st-history">
        <li v-for="one in part.draft.history" :key="one.number" :class="{now: one.number === part.draft.published.number}">
          <b>{{ one.number }}</b><span><strong>{{ one.author }}</strong> {{ when(one.on) }}<small>{{ one.note || t('No note') }}</small></span>
          <em v-if="one.number === part.draft.published.number">{{ t('Shown to everybody') }}</em>
          <button v-else type="button" class="btn" @click="bringBack(part, one.number)">{{ t('Bring it back') }}</button>
        </li>
        <li v-if="part.draft.shipped" key="shipped">
          <span><strong>{{ beginning }}</strong><small>{{ t('Before anything was arranged here') }}</small></span>
          <button v-if="isArranged" type="button" class="btn" @click="isAsking = true">{{ t('Bring it back') }}</button>
          <em v-else>{{ t('What you see now') }}</em>
        </li>
      </ol>
    </template>
    <AsShipped v-if="isAsking" @close="isAsking = false" @done="$emit('close')" />
  </DialogBox>
</template>
