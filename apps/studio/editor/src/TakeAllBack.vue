<script>
// Asks before everything that was made in Studio is taken back: what that means, what stays, and what to look at first. Some of that
// stops it; the server refuses it then as well.
import { computed, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import { focus } from '@client/shared/focus.js'
import { oneAtATime } from '@client/shared/one-at-a-time.js'
import StudioIcon from './kit/StudioIcon.vue'
import { takeAllBack } from './made-here.js'

// What is said of each thing to look at, by why it is there.
const SAID = {
  built_on: ({ name }) => t('Other views inherit from what was made in Studio: {0}. Delete them or let them inherit from another view first.', name),
  menu: ({ name, on }) => t('Somebody put this into the menu of "{0}", and it goes with it: {1}', name, on),
  seen: ({ name, on }) => t('{0}: more people see this then: {1}', name, on),
  forbidden: () => t('Some of what was made here is not yours to change, so not everything can be taken back.'),
  many: () => t('There is too much here to take back at once. Put the largest things back one by one.'),
}
const ICONS = { built_on: 'stop', menu: 'menu', seen: 'eye', forbidden: 'lock', many: 'stop' }

export default {
  name: 'TakeAllBack',
  directives: { focus },
  components: { DialogBox, StudioIcon },
  props: { made: Object }, // what the server said there is: readMade in made-here.js
  emits: ['close', 'taken'],

  setup(props, { emit, expose }) {
    expose({})
    const before = computed(() => props.made.before.map((one, at) => ({ key: at, icon: ICONS[one.why], stops: one.stops, words: SAID[one.why](one) })))
    const isStopped = computed(() => before.value.some((one) => one.stops))
    const busy = ref(false)
    const go = oneAtATime(() => attempt(async () => emit('taken', await takeAllBack(props.made.mark))), busy)
    return { before, isStopped, busy, go, t }
  },
}
</script>

<template>
  <DialogBox :title="t('Take back everything made in Studio?')" question middle :busy="busy" @close="$emit('close')">
    <p>{{ t('Every screen, document and menu of an app is as the app ships it again. Own apps and dashboards leave the menu, own documents leave the Print menu, automations are switched off. Nothing is deleted. Each thing can be brought back from its history, or put back in the menu.') }}</p>
    <p>{{ t('The paper of the company stays as it is.') }}</p>
    <template v-if="before.length">
      <p class="st-hint">{{ t('Look at this first') }}</p>
      <ul class="st-needs"><li v-for="one in before" :key="one.key" :class="{stops: one.stops}"><span class="st-sign"><StudioIcon :name="one.icon" :size="16" /></span><span>{{ one.words }}</span></li></ul>
    </template>
    <template #foot>
      <button type="button" class="btn danger" :disabled="busy || isStopped" @click="go">{{ t('Take everything back') }}</button>
      <button v-focus type="button" class="btn primary" :disabled="busy" @click="$emit('close')">{{ t('Leave it as it is') }}</button>
    </template>
  </DialogBox>
</template>
