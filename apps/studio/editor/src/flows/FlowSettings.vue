<script>
// The panel for the automation itself: its name, whether it is switched on, whose rights it has, and deleting it.
import { computed, ref, watch } from 'vue'

import { attempt, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import PanelSwitch from '../kit/PanelSwitch.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import RemoveFlow from './RemoveFlow.vue'

export default {
  name: 'FlowSettings',
  components: { PanelSwitch, RemoveFlow, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const board = useSide()
    const name = ref('')
    const busy = ref(false)
    const record = computed(() => board.record)
    watch(() => record.value?.name, (now) => (name.value = now || ''), { immediate: true })
    const isRenamed = computed(() => Boolean(name.value.trim()) && name.value.trim() !== record.value?.name)
    const change = oneAtATime(attempt, busy)
    const rename = () =>
      isRenamed.value &&
      change(async () => {
        await board.rename(name.value.trim())
        notify(t('It has its new name.'), 'ok')
      })
    // Only whoever it works as switches it on: nobody lends the rights of somebody else.
    const canTurn = computed(() => Boolean(record.value?.published) && (record.value.on || record.value.mine))
    const turn = (isOn) => change(() => board.turn(isOn))
    const why = computed(() => {
      const { published, mine, owner, on } = record.value || {}
      const whose = mine ? t('It works with your rights.') : owner ? t('It works with the rights of {0}.', owner) : t('Nobody is there any more whose rights it had.')
      const how = !on && !mine ? t('Publish it yourself to switch it on: then it works with yours.') : ''
      return published ? [whose, how].filter(Boolean).join(' ') : t('It is switched on when you publish it, and works with your rights.')
    })
    return { board, record, name, busy, isRenamed, rename, canTurn, turn, why, t }
  },
}
</script>

<template>
  <form class="st-row" @submit.prevent="rename"><label><span class="st-label">{{ t('Name') }}</span><input :value="name" type="text" maxlength="60" @input="name = $event.target.value"></label>
    <button v-if="isRenamed" type="submit" class="fl-rename st-button" :disabled="busy"><StudioIcon name="tick" />{{ t('Call it so') }}</button></form>
  <PanelSwitch v-if="canTurn" :key="String(record.on)" :label="t('Switched on')" :hint="why" :model-value="record.on" @update:model-value="turn" />
  <p v-else class="st-hint">{{ why }}</p>
  <footer class="st-acts"><button type="button" class="st-button" @click="board.asking = 'remove'"><StudioIcon name="trash" /><b>{{ t('Delete it...') }}</b></button></footer>
  <RemoveFlow v-if="board.asking === 'remove'" @close="board.asking = ''" />
</template>
