<script>
// Asks how a dashboard is to go: out of the menu, with everything kept, or for good, for which its name is typed.
import { computed, ref } from 'vue'

import { attempt, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'

export default {
  name: 'TakeDashboard',
  directives: { focus },
  components: { DialogBox, StudioIcon },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const side = useSide()
    const known = side.nameKnown()
    const ways = [
      ...(side.record?.state === 'shown' ? [['hide', 'eye', t('Take it out of the menu'), t('Nobody can open it. You can put it back.')]] : []),
      ['delete', 'trash', t('Delete it for good'), t('With all its versions. It cannot be brought back.')],
    ]
    const way = ref(ways[0][0])
    const typed = ref('')
    const busy = ref(false)
    // Spaces at its ends are not seen in the name, so they need not be typed.
    const isSure = computed(() => way.value === 'hide' || typed.value.trim() === known.trim())
    const go = oneAtATime(async () => {
      if (isSure.value) {
        await attempt(async () => {
          await (way.value === 'hide' ? side.takeDown() : side.takeAway(known))
          notify(way.value === 'hide' ? t('It is out of the menu.') : t('The dashboard is deleted. What it counted is where it was.'), 'ok')
          emit('close')
        })
      }
    }, busy)
    return { known, ways, way, typed, busy, isSure, go, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Take the dashboard away?')" question middle :busy="busy" @close="$emit('close')">
    <div class="st-works" role="group" :aria-label="t('Take the dashboard away?')"><button v-for="[key, icon, title, hint] in ways" :key="key" type="button" :class="{on: key === way}" :aria-pressed="key === way" @click="way = key">
      <StudioIcon :name="icon" :size="24" /><b>{{ title }}</b><small>{{ hint }}</small></button></div>
    <label v-if="way === 'delete' && known.trim()" class="st-row"><span class="st-label">{{ t('Type the name of the dashboard to delete it') }}</span><input v-model="typed" type="text" autocomplete="off" :placeholder="known"></label>
    <template #foot>
      <button type="button" class="btn danger" :disabled="busy || !isSure" @click="go">{{ way === 'hide' ? t('Take it out') : t('Delete it') }}</button>
      <button v-focus type="button" class="btn primary" :disabled="busy" @click="$emit('close')">{{ t('Keep it') }}</button>
    </template>
  </DialogBox>
</template>
